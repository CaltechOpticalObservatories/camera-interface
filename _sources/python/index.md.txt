# Python bindings

`camera_interface` lets a Python process own a camera directly: no `camerad` process, no socket, no
text protocol. Constructing a `Camera` performs the same one-time setup `camerad` does at startup,
then the command set is available as methods.

```python
import camera_interface

camera = camera_interface.Camera("reference.cfg")
camera.open()
camera.load()
camera.power("on")
camera.exptime("1.5")
camera.expose("1")
```

Use it when the caller *is* the control system, so the text protocol would only be overhead. Keep
`camerad` when several clients share one camera, or when the camera must outlive the client.

## Packages built on the module

- [pycamerad](https://github.com/COO-Utilities/pycamerad) wraps `Camera` in typed methods, so
  `exptime()` returns a float and `set_config()` takes a dict. Subclass it for instrument commands.
- [libby-camerad](https://github.com/COO-Utilities/libby-camerad) builds on pycamerad to publish the
  camera as [libby](https://github.com/CaltechOpticalObservatories/libby) keywords, as a service a
  project's own libby daemon composes. A sequencer in another process drives the camera through
  those keywords.

## Installing

`pip install` compiles `camerad` and the module together and puts both in the environment, so
`import camera_interface` needs no `PYTHONPATH` and `camerad` is on `PATH`:

```bash
pip install ./camera-interface
```

Any CMake option can be passed the same way, so
`--config-settings=cmake.define.ENABLE_SHM_OUTPUT=ON` works too. `CONTROLLER` defaults to `archon`
and `BUILD_PYTHON_MODULE` is forced on. pybind11 comes from the build requirements into an isolated
build environment and is never installed into the target environment.

A compiler and the full C++ dependency set must be present wherever `pip install` runs, since it
builds from source.

:::{important}
This builds the core with no instrument. An instrument's module comes from that instrument's own
repository. The controller and instrument are fixed when a wheel is built, so have the caller
assert which build it got:

```python
assert camera_interface.instrument_name() == "reference"
```
:::

Alternatively `cmake -DBUILD_PYTHON_MODULE=ON` builds it in the source tree, where importing means
putting the build's `lib` directory on `PYTHONPATH`.

## Command coverage

Every command `camerad` accepts is reachable, through three routes:

Base commands
: Bound as methods: `open`, `close`, `load`, `power`, `exptime`, `expose`, `abort`, `key`,
  `datacube` and the rest.

Instrument commands
: `instrument_cmd(command, args)`, a deliberate passthrough rather than one binding each, so a build
  whose instrument gains a command exposes it with no change to the module. Enumerate with
  `instrument_commands()`.

Controller commands
: `controller_cmd(command, args)` for `raw`, `readacf`, `loadtiming`, `heater`, `sensor` and the
  other Archon-only commands. It forwards any other name to the instrument, as camerad does.

Only `exit` is missing, since the process belongs to the caller.

## Errors

A command that fails raises `camera_interface.CommandError`, a `RuntimeError` whose text carries
the command's own reply and the ERROR entries camerad logged while it ran, from any thread
(readout threads included). `command` names the command and `messages` lists those entries as
`(function, message)` pairs:

```python
try:
    camera.expose("1")
except camera_interface.CommandError as error:
    log.error("exposure failed: %s", error)
```

Commands that succeed return the command's return string, which is often empty.

## Concurrency

Blocking commands release the GIL while they run, so a long `expose()` leaves the rest of the
process responsive. For a daemon that is the difference between one exposure stalling and its whole
RPC loop stalling.

This does not make the object thread-safe. The underlying interface serializes hardware access, but
issuing conflicting commands from several threads is still a logic error.

## Frame outputs

The frame outputs are configured from the `.cfg` exactly as they are for `camerad`, and
`output_status()` reports on them. It returns a list of dicts, one per configured output:

```python
for output in camera.output_status():
    print(output["name"], output["frames_written"],
          output["frames_dropped"], output["last_written"], output["last_error"])
```

`last_error` holds the output's most recent failure that reached no command, such as the FITS
writer failing to write a queued frame after `expose()` returned; it is empty when there is none.

:::{warning}
`output_status()` is a snapshot, never a barrier. The FITS writer queues and drops frames by design,
and nothing in this API lets a caller stall acquisition by waiting on an output, because that would
serialize acquisition behind disk I/O. Anything that must be woken per frame should attach to the
[shared-memory segment](../configuration/frame-outputs.md), which posts a semaphore per frame.
:::

## Logging

Logging follows `LOG_STDERR` from the `.cfg`, overridable per session with `log_to_stderr=`:

```python
camera = camera_interface.Camera("reference.cfg", log_to_stderr=True)
```

The C++ log always goes to its daily file under `LOGPATH` regardless.

`set_warning_handler()` hands each WARNING camerad logs to a Python callable, once the command or
construction that was running returns, so warnings can join the caller's own logging:

```python
log = logging.getLogger("camera")
camera_interface.set_warning_handler(lambda function, message: log.warning("%s: %s", function, message))
```

## API

```{eval-rst}
.. only:: has_python_module

   .. automodule:: camera_interface
      :members:
      :undoc-members:
      :member-order: bysource

.. only:: not has_python_module

   .. note::

      The API reference is generated from the compiled module, which was not importable when these
      docs were built. Build with ``-DBUILD_PYTHON_MODULE=ON`` or ``pip install .`` and rebuild the
      docs to see it. The published documentation always includes it.
```

## Examples

`python/examples/shm_read_frames.py` is a streaming shared-memory consumer that blocks on the
stream's semaphore and flags frames it missed. See
[frame outputs](../configuration/frame-outputs.md) for what it needs.

`python/examples/raw_channel_sweep.py` captures a pre-CDS waveform from each of several channels.
The Archon covers one channel per exposure, so the script loops `RAWSEL`, exposes, and fetches,
ending with one RAW file per channel alongside each paired image:

```bash
python python/examples/raw_channel_sweep.py --config lris2.cfg \
    --fits-dir /tmp/images --channels 0-3,18-21
```

It reports the module inventory from `SYSTEM` rather than inferring a slot from `RAWSEL`, for the
reason given under [raw samples](../commands/controller.md#raw-samples).

`--repeat` takes several frames per channel. Since `expose()` reports success even when the readout
timed out, the script treats a repeated frame number as a failure rather than handing back the same
buffer twice. `--keep-config` reads the ACF host-side only, leaving the controller's applied
configuration alone, and then needs `--mode` to name the mode that `load` would have selected.
