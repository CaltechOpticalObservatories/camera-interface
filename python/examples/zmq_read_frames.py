"""Receive frames from camerad's ZeroMQ output.

camerad's ZmqWriter publishes each frame as a three-part message on a PUB
socket: the topic (ZMQ_TOPIC, plus ".<stream>" for streams other than the
image), JSON metadata, and the raw pixels. Exposure start and end arrive as
two-part control messages. The wire format is documented on the frame
outputs page of the camerad docs.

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


@dataclass(frozen=True)
class Control:
    """A message without pixels: exposure_started status or end_exposure."""

    topic: str
    metadata: dict[str, Any]


def read_frames(
    endpoint: str, topic: str = DEFAULT_TOPIC, context: zmq.Context | None = None
) -> Iterator[Frame | Control]:
    """Yield each frame and control message as it arrives."""
    context = context or zmq.Context.instance()
    with context.socket(zmq.SUB) as socket:
        socket.connect(endpoint)
        socket.subscribe(topic)
        while True:
            topic_part, metadata_part, *pixel_part = socket.recv_multipart()
            metadata = json.loads(metadata_part)
            if metadata["version"] != WIRE_VERSION:
                raise RuntimeError(f"unsupported wire version {metadata['version']}")
            if metadata["type"] != "frame":
                yield Control(topic_part.decode(), metadata)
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


def describe_control(control: Control) -> str:
    """Return a one-line summary of a control message."""
    meta = control.metadata
    match meta["type"]:
        case "status":
            return f"{meta['state']} nseq={meta['nseq']}"
        case "end_exposure":
            message = f" {meta['message']}" if meta["message"] else ""
            return f"end of exposure {meta['status']} frames_sent={meta['frames_sent']}{message}"
        case _:
            return f"{meta['type']}: {meta}"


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
    if args.fits_dir:
        args.fits_dir.mkdir(parents=True, exist_ok=True)

    received = 0
    for frame in read_frames(args.endpoint, args.topic):
        if isinstance(frame, Control):
            print(describe_control(frame))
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
