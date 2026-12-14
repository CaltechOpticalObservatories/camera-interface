"""Drive a camera through the camera_interface module against the emulator.

The module owns the controller connection, so every wait here is on a condition
the camera reports rather than on a duration. Exits non-zero on the first
failure.
"""

from __future__ import annotations

import argparse
import json
import pathlib
import sys
import time

import camera_interface
import zmq

from fits_header_check import CheckFailed, check, check_file

EXPECTED_CONTROLLER = "archon"

# The FITS writer queues and drops by design, so a test that wants to see a
# file has to wait for it rather than expect it synchronously
WRITE_TIMEOUT_S = 30.0
POLL_INTERVAL_S = 0.1

ZMQ_RECEIVE_TIMEOUT_MS = 30_000
SUBSCRIBER_JOIN_S = 0.5

# Nonzero so the header's EXPTIME is checked against a value something had to carry
EXPTIME_S = 1.5


def check_build_identity(expected_instrument: str) -> None:
    """Confirm the module was built for the instrument this run expects."""
    instrument = camera_interface.instrument_name()
    controller = camera_interface.controller_name()
    print(f"build: instrument={instrument} controller={controller}")
    check(instrument == expected_instrument,
          f"expected instrument {expected_instrument}, got {instrument}")
    check(controller == EXPECTED_CONTROLLER,
          f"expected controller {EXPECTED_CONTROLLER}, got {controller}")


def check_introspection(camera: camera_interface.Camera) -> None:
    """Confirm the enumerated instrument commands include no unknown name."""
    commands = camera.instrument_commands()
    print(f"instrument commands: {commands}")
    check("nosuchcommand" not in commands,
          "an unknown command was enumerated as an instrument command")


def check_exptime_units(camera: camera_interface.Camera) -> None:
    """Confirm an explicit unit overrides the config's default of seconds."""
    reply = camera.exptime("1500 ms").strip()
    check(reply.startswith("1.500"), f"expected 1.500 from \"1500 ms\", got {reply!r}")


def wait_for_writes(camera: camera_interface.Camera) -> list[dict]:
    """Return output status once every configured output has written, or time out."""
    deadline = time.monotonic() + WRITE_TIMEOUT_S
    while time.monotonic() < deadline:
        status = camera.output_status()
        if status and all(output["frames_written"] >= 1 for output in status):
            return status
        time.sleep(POLL_INTERVAL_S)
    raise CheckFailed(f"not every output wrote within {WRITE_TIMEOUT_S}s: "
                      f"{camera.output_status()}")


def check_raw_needs_enabling(camera: camera_interface.Camera) -> None:
    """Confirm a read is refused until capture is actually enabled."""
    try:
        camera.controller_cmd("raw", "read")
    except RuntimeError:
        return
    raise CheckFailed("raw read was accepted with RAWENABLE=0")


def config_values(reply: str) -> dict[str, str]:
    """Parse KEY=VALUE reply lines."""
    return dict(line.split("=", 1) for line in reply.splitlines() if line)


def check_runtime_config(camera: camera_interface.Camera) -> None:
    """Confirm config writes a batch, reports the drift from the ACF, and rejects a typo whole."""
    original = config_values(camera.controller_cmd("config", "SHP1 MOD4/SLOWSLEWRATE1"))

    written = config_values(camera.controller_cmd("config", "SHP1=161 MOD4/SLOWSLEWRATE1=101"))
    check(written == {"SHP1": "161", "MOD4/SLOWSLEWRATE1": "101"}, f"unexpected write reply {written}")

    drift = camera.controller_cmd("config", "diff")
    check(f"SHP1=161\tACF={original['SHP1']}" in drift, f"diff did not report SHP1: {drift!r}")

    try:
        camera.controller_cmd("config", "SHP1=170 NOSUCHKEY=1")
    except RuntimeError:
        pass
    else:
        raise CheckFailed("a batch with an unknown key was accepted")
    check(config_values(camera.controller_cmd("config", "SHP1"))["SHP1"] == "161",
          "a rejected batch still wrote SHP1")

    camera.controller_cmd("config", " ".join(f"{key}={value}" for key, value in original.items()))
    check(camera.controller_cmd("config", "diff") == "", "restoring the ACF values left a diff")


def check_raw_streams_apart(camera: camera_interface.Camera,
                            fits_dir: pathlib.Path,
                            image_files: list[pathlib.Path]) -> None:
    """Confirm a raw capture lands beside the image rather than on top of it.

    RAW carries its own geometry, so sharing an output with the image would
    either overwrite the file or resize the stream.
    """
    before_raw = set(fits_dir.glob("*_raw.fits"))

    # The Archon captures raw alongside the frame, so enabling it has to
    # precede the exposure it should appear in
    camera.controller_cmd("raw", "set RAWENABLE 1")
    camera.expose("1")
    camera.controller_cmd("raw", "read")
    wait_for_writes(camera)

    raw_files = sorted(set(fits_dir.glob("*_raw.fits")) - before_raw)
    check(bool(raw_files), f"no raw FITS file appeared in {fits_dir}")
    for path in raw_files:
        print(f"raw: {path} ({path.stat().st_size} bytes)")
        check(path not in image_files, f"{path} overwrote an image file")


def check_shm_streams_apart(shm_dir: pathlib.Path, segment: str) -> None:
    """Confirm the raw frames went to their own segment, not the image's."""
    image = shm_dir / f"{segment}.im.shm"
    raw = shm_dir / f"{segment}_raw.im.shm"
    check(image.is_file(), f"no image segment at {image}")
    check(raw.is_file(), f"no raw segment at {raw}; raw shared the image stream")
    print(f"segments: {image.name} {image.stat().st_size}B, "
          f"{raw.name} {raw.stat().st_size}B")


def subscribe(endpoint: str) -> zmq.Socket:
    """Subscribe to every stream on the ZeroMQ output."""
    socket = zmq.Context.instance().socket(zmq.SUB)
    socket.setsockopt(zmq.RCVTIMEO, ZMQ_RECEIVE_TIMEOUT_MS)
    socket.connect(endpoint)
    socket.subscribe("")
    return socket


def check_zmq_frames(socket: zmq.Socket, instrument: bool) -> None:
    """Assert exposure start, image frames with headers, and a matching end of exposure."""
    frames = []
    started = False
    while True:
        try:
            parts = socket.recv_multipart()
        except zmq.Again as timeout:
            raise CheckFailed("ZeroMQ output sent no end_exposure") from timeout
        metadata = json.loads(parts[1])
        if metadata["type"] == "status":
            started = metadata == {"version": 1, "type": "status",
                                   "state": "exposure_started", "nseq": 1}
            continue
        if metadata["type"] == "end_exposure":
            break
        frames.append((parts, metadata))
    check(started, "ZeroMQ output sent no exposure_started status for nseq 1")
    check(bool(frames), "ZeroMQ output sent no frame")
    check(metadata["status"] == "ok", f"end_exposure status {metadata['status']}: {metadata['message']}")
    check(metadata["frames_sent"] == len(frames),
          f"end_exposure frames_sent {metadata['frames_sent']}, received {len(frames)}")
    for parts, metadata in frames:
        height, width = metadata["shape"]
        bytes_per_pixel = int(metadata["dtype"][-1])
        check(len(parts[2]) == height * width * bytes_per_pixel,
              f"{parts[0]!r}: {len(parts[2])} pixel bytes for shape {metadata['shape']}")
        header = {card[0]: card[1] for card in metadata["header"]}
        if instrument:
            check(header.get("EXPTIME") == EXPTIME_S, f"{parts[0]!r}: EXPTIME {header.get('EXPTIME')}")
        print(f"zmq: {parts[0].decode()} shape={metadata['shape']} dtype={metadata['dtype']} "
              f"keys={len(header)}")


def run(config_path: str, fits_dir: pathlib.Path, expected_instrument: str,
        shm_dir: pathlib.Path | None, segment: str | None,
        zmq_endpoint: str | None) -> None:
    """Take exposures through the module and verify they reached disk."""
    check_build_identity(expected_instrument)

    before = set(fits_dir.glob("*.fits"))

    camera = camera_interface.Camera(config_path, log_to_stderr=True)
    camera.open()
    camera.load()
    camera.power("on")
    # A load selects no exposure mode
    camera.exposure_mode("SINGLE")

    check_exptime_units(camera)

    camera.exptime(str(EXPTIME_S))
    print(f"power={camera.power()} exptime={camera.exptime()}")

    check_introspection(camera)
    check_raw_needs_enabling(camera)
    check_runtime_config(camera)

    subscriber = subscribe(zmq_endpoint) if zmq_endpoint else None
    # PUB drops messages sent before a subscriber has joined
    time.sleep(SUBSCRIBER_JOIN_S)
    camera.expose("1")
    if subscriber is not None:
        check_zmq_frames(subscriber, instrument=expected_instrument != "none")

    # Asserted in process because the SHM segment is destroyed when the writer
    # closes, so an external reader would race this script's exit
    for output in wait_for_writes(camera):
        print(f"output: {output}")
        check(output["frames_dropped"] == 0,
              f"{output['name']} dropped {output['frames_dropped']} frames")

    written = sorted(set(fits_dir.glob("*.fits")) - before)
    check(bool(written), f"no new FITS file appeared in {fits_dir}")
    for path in written:
        print(f"wrote: {path} ({path.stat().st_size} bytes)")
        check_file(path, EXPTIME_S, instrument=expected_instrument != "none")

    check_raw_streams_apart(camera, fits_dir, written)
    if shm_dir is not None and segment is not None:
        check_shm_streams_apart(shm_dir, segment)

    camera.close()


def main() -> int:
    """Parse arguments, run the checks, and report pass or fail."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", required=True, help="camerad .cfg to use")
    parser.add_argument("--fits-dir", required=True,
                        help="directory the FITS writer is configured to use")
    parser.add_argument("--instrument", default="none",
                        help="instrument the module is expected to report")
    parser.add_argument("--shm-dir", help="directory the SHM writer is configured to use")
    parser.add_argument("--shm-segment", help="segment name the SHM writer is configured to use")
    parser.add_argument("--zmq-endpoint", help="endpoint to subscribe to the ZeroMQ output on")
    args = parser.parse_args()

    try:
        run(args.config, pathlib.Path(args.fits_dir), args.instrument,
            pathlib.Path(args.shm_dir) if args.shm_dir else None,
            args.shm_segment, args.zmq_endpoint)
    except CheckFailed as failure:
        print(f"FAIL: {failure}", file=sys.stderr)
        return 1
    except RuntimeError as failure:
        print(f"FAIL: camera command failed: {failure}", file=sys.stderr)
        return 1

    print("PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
