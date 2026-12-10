"""Receive frames from camerad's ZeroMQ output.

camerad's ZmqWriter publishes each frame as a three-part message on a PUB
socket: the topic (ZMQ_TOPIC, plus ".<stream>" for streams other than the
image), JSON metadata, and the raw pixels. The wire format is documented on
the frame outputs page of the camerad docs.

Needs pyzmq and numpy; astropy only with --fits-dir.

    python zmq_read_frames.py --endpoint tcp://camera-host:5556 --count 10
    python zmq_read_frames.py --endpoint tcp://camera-host:5556 --fits-dir /tmp/frames
"""

from __future__ import annotations

import argparse
import json
import sys
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
import zmq

DEFAULT_ENDPOINT = "tcp://localhost:5556"
DEFAULT_TOPIC = "camera"
WIRE_VERSION = 1


@dataclass(frozen=True)
class Frame:
    """One received frame with its metadata and FITS header cards."""

    topic: str
    metadata: dict[str, Any]
    pixels: np.ndarray

    @property
    def header(self) -> list[tuple[str, Any, str]]:
        """Return the FITS header as (keyword, value, comment) cards."""
        return [tuple(card) for card in self.metadata["header"]]


def read_frames(
    endpoint: str, topic: str = DEFAULT_TOPIC, context: zmq.Context | None = None
) -> Iterator[Frame | None]:
    """Yield each frame as it arrives, and None at the end of each exposure."""
    context = context or zmq.Context.instance()
    with context.socket(zmq.SUB) as socket:
        socket.connect(endpoint)
        socket.subscribe(topic)
        while True:
            topic_part, metadata_part, *pixel_part = socket.recv_multipart()
            metadata = json.loads(metadata_part)
            if metadata["version"] != WIRE_VERSION:
                raise RuntimeError(f"unsupported wire version {metadata['version']}")
            if metadata["type"] == "end_exposure":
                yield None
                continue
            pixels = np.frombuffer(pixel_part[0], dtype=metadata["dtype"]).reshape(
                metadata["shape"]
            )
            yield Frame(topic_part.decode(), metadata, pixels)


def save_fits(frame: Frame, directory: Path) -> Path:
    """Write one frame and its header as a FITS file."""
    # Optional dependency, only needed when saving
    from astropy.io import fits  # pylint: disable=import-outside-toplevel

    stream = frame.metadata["stream"] or "image"
    path = directory / f"{stream}_{frame.metadata['frame_number']:06d}.fits"
    fits.PrimaryHDU(frame.pixels, fits.Header(frame.header)).writeto(path, overwrite=True)
    return path


def main() -> int:
    """Print or save frames until --count frames have arrived."""
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--endpoint", default=DEFAULT_ENDPOINT, help="camerad ZMQ_ENDPOINT to connect to"
    )
    parser.add_argument(
        "--topic", default=DEFAULT_TOPIC, help="ZMQ_TOPIC, or topic.stream for one stream"
    )
    parser.add_argument(
        "--count", type=int, default=0, help="stop after this many frames (0 runs forever)"
    )
    parser.add_argument("--fits-dir", type=Path, help="save each frame as a FITS file here")
    args = parser.parse_args()

    received = 0
    for frame in read_frames(args.endpoint, args.topic):
        if frame is None:
            print("end of exposure")
            continue
        meta = frame.metadata
        print(
            f"{frame.topic} frame={meta['frame_number']} seq={meta['sequence_number']} "
            f"shape={frame.pixels.shape} mean={frame.pixels.mean():.1f} keys={len(meta['header'])}"
        )
        if args.fits_dir:
            print(f"  wrote {save_fits(frame, args.fits_dir)}")
        received += 1
        if received == args.count:
            return 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
