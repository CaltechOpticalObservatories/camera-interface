# Frame output keys

Every instrument publishes each acquired frame to zero or more outputs, built at startup from these
keys. The outputs are independent: any combination can be enabled.

## FITS

Writes one FITS file per frame. A queue and a dedicated writer thread keep the readout thread from
ever blocking on disk.

| Key | Default | Meaning |
|---|---|---|
| `FITS_ENABLED` | `no` | Enable the FITS writer |
| `FITS_OUTPUT_DIR` | `/tmp/images` | Base directory. Must already exist. |
| `FITS_AUTODIR` | `no` | Write into a `YYYYMMDD` subdirectory of `FITS_OUTPUT_DIR` |
| `FITS_BASENAME` | `tracking` | Base filename |
| `FITS_QUEUE_SIZE` | `32` | Frames buffered for the writer thread. The oldest is dropped when full. |
| `FITS_DRAIN_TIMEOUT_MS` | `5000` | How long to keep draining the queue at shutdown before giving up |

:::{warning}
Dropping frames is the designed behaviour, not a failure mode: disk is slower than acquisition can
be, and stalling acquisition to wait for a write would be worse. If you need every frame, size
`FITS_QUEUE_SIZE` for the burst and watch the dropped count in `output_status()`.
:::

## Shared memory

Publishes each frame as an [ImageStreamIO](https://github.com/milk-org/ImageStreamIO) stream, which
AO frameworks such as [cacao](https://github.com/cacao-org/cacao) read directly. Needs a build with
`-DENABLE_SHM_OUTPUT=ON`.

| Key | Default | Meaning |
|---|---|---|
| `SHM_ENABLED` | `no` | Enable the shared-memory writer |
| `SHM_SEGMENT_NAME` | `camera` | ImageStreamIO stream name |
| `SHM_RING_BUFFER_SIZE` | `4` | Depth of the internal history ring buffer (`CBsize`). Separate from the live frame a real-time reader sees. |
| `SHM_DIR` | unset | Directory ImageStreamIO writes into. Unset falls back to `MILK_SHM_DIR`, then `/milk/shm`. If set, it must exist and be writable. |

Frame geometry is deliberately not a key. An ImageStreamIO stream's geometry is fixed for its
lifetime, so the writer recreates the stream whenever the geometry changes from what is allocated.

Unlike the FITS writer, this output posts a semaphore per frame, so it is the right attachment point
for anything that has to wake up on every frame. The semaphores live inside the segment, so a reader
opens it read-write; segments are created `0666` so any local user can attach.

### Readers

`camerad-shm-reader` prints geometry, keywords and pixel statistics once, for diagnostics:

```bash
camerad-shm-reader <segment-name> [shm-dir]
```

`python/examples/shm_read_frames.py` is a streaming consumer that blocks on the semaphore and flags
frames it missed:

```bash
python python/examples/shm_read_frames.py --segment camera --count 10
```

It needs numpy and `ImageStreamIOWrap`, the Python wrapper from the ImageStreamIO source tree built
with `-DPYTHON_WRAPPER=ON`. The wrapper is not on PyPI.

## ZeroMQ

Publishes each frame and its FITS header on a [ZeroMQ](https://zeromq.org) PUB socket, so any
number of readers on other hosts can subscribe over TCP. Needs a build with
`-DENABLE_ZMQ_OUTPUT=ON` and `cppzmq-dev`.

| Key | Default | Meaning |
|---|---|---|
| `ZMQ_ENABLED` | `no` | Enable the ZeroMQ writer |
| `ZMQ_ENDPOINT` | `tcp://*:5556` | Endpoint the PUB socket binds |
| `ZMQ_TOPIC` | `camera` | Topic prefix for this camera's streams |
| `ZMQ_SEND_HWM` | `4` | Frames queued per subscriber before new frames are dropped |

Sends never block readout: a frame that does not fit in a subscriber's queue is dropped for that
subscriber and counted in `output_status()`. PUB delivers nothing sent before a subscriber
connected, so connect before starting the exposure.

### Wire format

Wire format version 1. Each frame is one multipart message of three parts:

| Part | Content |
|---|---|
| topic | `ZMQ_TOPIC` for the image; `ZMQ_TOPIC.<stream>` for other streams, e.g. `camera.raw`. Subscribing to `ZMQ_TOPIC` receives all of them. |
| metadata | UTF-8 JSON object, below |
| pixels | Raw pixels, row-major, little-endian, exactly `height * width * itemsize` bytes |

```json
{
  "version": 1,
  "type": "frame",
  "frame_number": 12,
  "sequence_number": 340,
  "timestamp": 1764600000123456,
  "stream": "",
  "shape": [516, 2048],
  "dtype": "<u2",
  "header": [["EXPTIME", 1.5, "exposure time in s"], ["OBJECT", "dark", ""]]
}
```

| Field | Meaning |
|---|---|
| `version` | Wire format version; a reader should reject versions it does not know |
| `type` | `frame`; control messages below use `status` and `end_exposure` |
| `frame_number` | Controller frame number |
| `sequence_number` | Per-stream counter |
| `timestamp` | Controller timestamp |
| `stream` | Stream name; empty for the image |
| `shape` | `[height, width]`, numpy order |
| `dtype` | numpy dtype string: `<u2` or `<u4` |
| `header` | FITS cards as `[keyword, value, comment]`, exposure keys then per-frame keys; values are JSON numbers, booleans or strings |

Control messages have two parts, `[ZMQ_TOPIC, metadata]`, and no pixels:

| Message | Sent | Fields |
|---|---|---|
| `{"version": 1, "type": "status", "state": "exposure_started", "nseq": 5}` | When an exposure command starts | `nseq`: exposures in the command |
| `{"version": 1, "type": "end_exposure", "status": "ok", "message": "", "frames_sent": 5}` | After the command's last frame | `status`: `ok` or `error`; `message`: why it failed; `frames_sent`: frames this output sent, so a reader can detect missing frames |

### Reading frames in Python

The format needs only pyzmq and numpy:

```python
import json
import numpy as np
import zmq

socket = zmq.Context().socket(zmq.SUB)
socket.connect("tcp://camera-host:5556")
socket.subscribe("camera")
while True:
    topic, metadata, *pixels = socket.recv_multipart()
    meta = json.loads(metadata)
    if meta["type"] != "frame":
        continue
    image = np.frombuffer(pixels[0], dtype=meta["dtype"]).reshape(meta["shape"])
```

With astropy, the header and pixels make a FITS file in one line:

```python
from astropy.io import fits

fits.PrimaryHDU(image, fits.Header([tuple(card) for card in meta["header"]])).writeto("frame.fits")
```

`python/examples/zmq_read_frames.py` wraps this as a generator, prints each frame, and saves FITS
files with `--fits-dir`:

```bash
python python/examples/zmq_read_frames.py --endpoint tcp://camera-host:5556 --count 10
```
