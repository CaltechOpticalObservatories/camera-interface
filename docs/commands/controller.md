# Controller commands

Commands that reach the detector controller rather than being interpreted by the server. This is
the escape hatch for anything the higher-level commands do not cover.

Two routes exist. `native` passes a command straight through and returns the reply. The commands
marked Archon in the [base command table](base.md) are implemented only by the Archon interface.
The server hands any name it does not recognize centrally to
`controller_cmd`, which handles the Archon's own commands and forwards the rest to the instrument.

## Archon

`native <cmd>` sends `<cmd>` to the Archon and returns its reply without parsing it, beyond
confirming that a reply came back. The commands most worth knowing:

`FRAME`
: Frame buffer status: which buffer is complete, frame numbers, timestamps and sizes.

`STATUS`
: Backplane status, including module temperatures, voltages and currents.

`SYSTEM`
: Module complement: what occupies each slot, with type, revision and version.

`TIMER`
: The controller's free-running timer, useful for checking the link is alive.

The server itself parses `FRAME`, `STATUS` and `SYSTEM` replies for its own bookkeeping, so use
`native` for inspection rather than as a control path.

Beyond `native`, the Archon-specific commands are `config` for configuration memory, `raw` for pre-CDS sample capture, `getp` and
`setp` for parameters, `inreg` for a VCPU input register, `loadtiming` and `readacf` for loading,
`acfmode` for ACF mode sections, `autofetch_mode`, and `heater` and `sensor` for the thermal modules. The
[configuration memory](#configuration-memory), [raw samples](#raw-samples) and [heater and sensor](#heater-and-sensor) syntax is below.

## ARC (AstroCam)

:::{warning}
`native` is not implemented on an ARC build. `AstroCamInterface::native` logs "not yet implemented"
and returns success, so the command replies `DONE` while doing nothing.

`controller_cmd` handles no commands of its own on an ARC build, so the commands in the Archon list
above that the server does not recognize pass to the instrument and return `not_supported` unless
the instrument handles them.
:::

Passing three-letter DSP commands through to an ARC controller is therefore not currently possible
from the command interface.

## Configuration memory

`config` reads and writes any `[CONFIG]` key of the loaded ACF on a running controller, so a value
can be tried without editing the ACF and loading it again. Keys use the ACF's own names.

```
config [ <KEY> [...] | <KEY>=<VAL> [...] | list [<glob>] | diff | constant <NAME>[=<VAL>] ]
```

| Form | Effect |
|---|---|
| `config <KEY> ...` | Report the keys as `KEY=VALUE` lines |
| `config <KEY>=<VAL> ...` | Write the keys, then send each apply command the batch needs once |
| `config list [<glob>]` | Report every key matching the glob, e.g. `config list MOD9/*` |
| `config diff` | Report each key whose value differs from the ACF file, as `KEY=<live>` then a tab and `ACF=<file>` |
| `config constant <NAME>[=<VAL>]` | Read or write the constant `NAME` without knowing which `CONSTANTn` holds it |

Every key in a batch is checked before anything is written, so one unknown key rejects the batch.
The apply command follows the key:

| Keys | Applied with |
|---|---|
| `MODn/DIO_*`, `MODn/VCPU_*` | `APPLYDIOn` |
| other `MODn/*` | `APPLYMODn` |
| `LINECOUNT`, `PIXELCOUNT`, `SAMPLEMODE`, `FRAMEMODE`, `LINESCAN`, `TAPLINES`, `TAPLINEn`, `SHP1/2`, `SHD1/2`, `RAW*` | `APPLYCDS` |
| `TRIG*`, `EXTCLOCK`, `FANDISABLE` | `APPLYSYSTEM` |
| `PARAMETERn` | `LOADPARAM <name>` |
| `LINES`, `LINEn`, `STATES`, `STATEn/*`, `PARAMETERS` | `LOADTIMING`, refused during an exposure |
| `CONSTANTn` | whatever the keys that use the constant need |

A constant takes effect where it is used, such as a clock level, slew rate or clamp, so a
`CONSTANTn` write re-applies every key whose value names it: `APPLYMODn` for module keys and
`LOADTIMING` for `STATEn/*` levels, which is refused during an exposure. A constant nothing uses is
only written. For example, with `MOD4/FASTSLEWRATE1=FASTSLEW`:

```
$ config constant FASTSLEW=750
CONSTANT1=FASTSLEW=750
```

writes `CONSTANT1` and sends `APPLYMOD03`.

Any other key, such as `BIGBUF`, `IP` or `PORT`, takes effect only with `load` and is refused.
`PARAMETERn` and `CONSTANTn` writes keep the name they define; use `setp` to change only a
parameter's value. Written values last until the next `load`.

## Raw samples

The Archon can capture a window of unprocessed ADC samples from a single channel alongside the
normal CDS frame, which is how a detector engineer inspects the output waveform for settling times,
sampling windows, reset level stability and clock feed through. `raw` configures and retrieves it.

```
raw [ config | set <KEY> <VAL> [...] | read ]
```

| Form | Effect |
|---|---|
| `raw config` | Report the six RAW keywords |
| `raw set <KEY> <VAL> ...` | Write the keyword(s) to configuration memory, then apply |
| `raw read` | Fetch the raw region of the newest buffer and dispatch it as a frame |
| `raw pair` | Fetch the image and the raw region of the newest buffer under one lock |

The keywords are `RAWENABLE`, `RAWSEL`, `RAWSTARTLINE`, `RAWENDLINE`, `RAWSTARTPIXEL` and
`RAWSAMPLES`. `RAWSAMPLES` is rounded up to a whole 1024-byte block per line.

:::{warning}
`RAWENABLE` takes effect at capture time, not at read time. The controller acquires raw samples
while it fills the frame buffer, so enabling it after an exposure cannot populate that buffer. Set
it before the exposure the samples should come from.

`raw set` can only write keywords that already exist in the loaded ACF, so an ACF that omits them
cannot be driven from the command interface at all.
:::

`raw read` refuses while `RAWENABLE` is 0. A controller with capture disabled reports zero raw
blocks and lines, which is indistinguishable from one that reports nothing, so the fetch would
otherwise return whatever happens to sit at the raw offset and label it as raw data.

The result is dispatched on its own stream, named `raw`, so it never collides with the image. The
FITS writer gives it a separate file and the shared-memory writer a separate segment. See
[frame output keys](../configuration/frame-outputs.md).

`raw pair` fetches the image and the raw region together. Fetching them with separate `read`
commands unlocks the buffer in between, which lets a new frame land there, so the two halves need
not describe the same exposure. `pair` holds one lock across both and dispatches them with the same
frame number, which is what makes them comparable. It reads whatever buffer is newest rather than
triggering an exposure, so it also works on a frame the controller already holds. It supports a
single detector and refuses otherwise, rather than dispatching part of a frame.

### Interpreting the samples

An AD channel and an ADM channel both arrive as an identical block of `uint16`, but they are not
sampled the same way:

AD
: 16 bits at 100 MHz, so consecutive samples are 10 ns apart.

ADM
: 18 bits at 12.5 MHz, truncated to 16 bits, with each value repeated eight times and dithered so
  that averaging the eight recovers the original 18-bit sample. The effective period is 80 ns.

Nothing in the data itself distinguishes the two, so `raw read` records the provenance in the
header instead.

| Keyword | Meaning |
|---|---|
| `RAWSEL` | The channel selector in force for the capture |
| `RAWMOD5` to `RAWMOD8` | `MODn_TYPE` of each slot `RAWSEL` can address |
| `RAWSAMP` | `RAWSAMPLES` |
| `RAWSLINE`, `RAWELINE` | `RAWSTARTLINE`, `RAWENDLINE` |
| `RAWSPIX` | `RAWSTARTPIXEL` |

Every candidate slot is reported rather than the one slot `RAWSEL` selects, because the mapping
from `RAWSEL` to a slot is not reliably known. See below.

### Module types and the RAWSEL range

The Archon manual is incomplete here and partly stale, and the GUI source distributed with the
controller is the better reference. `archongui/src/archon.h` carries the full module type list,
where the manual stops at `16+: Unknown`:

| Type | Module |
|---|---|
| 6 | Atlas |
| 16 | DriverX |
| 17 | ADM |
| 18 | Unknown, the sentinel |

`archongui/src/archongui.cpp` then builds its Raw Channel Select control with
`for (i = 1; i <= 72; i++)` and stores the zero-based index as `RAWSEL`, so the selector spans 0 to
71. That is 18 channels across each of slots 5 to 8, matching the ADM channel layout. The manual
instead documents `RAWSEL` as 0 to 15, four per slot, described purely in terms of AD modules.

:::{note}
The two strides disagree, and on a chassis with a mix of AD and ADM modules they resolve the same
`RAWSEL` to different slots. `camerad` therefore derives nothing from `RAWSEL` and records it
verbatim beside the type of every slot it could refer to, leaving the reader to resolve it.
:::

## Bias voltages

```
bias [ list [<mod>] | <channel> [ <volts> | <FIELD> <VAL> ... ] ]
```

`<channel>` is either `<mod> <chan>` or the channel's `LABEL`, quoted when it contains spaces:
`bias "Bias Gate" 2.4` and `bias 10 1 2.4` set the same key. A label that matches no channel, or
more than one, is refused.

A bias board's channels fall into banks that share a key prefix, and the banks differ in what they
carry, so a channel is addressed by a number that spans the whole board:

| board | bank | channels | range | enable | current limit |
|---|---|---|---|---|---|
| LVBias, LVXBias | `LVLC`, `LVHC` | 1 to 24, 25 to 30 | -14 to +14 V | high current only | high current only |
| HVBias, HVXBias | `HVLC`, `HVHC` | 1 to 24, 25 to 30 | 0 to +31 V | high current only | high current only |
| XVBias | `XVP`, `XVN` | 1 to 4, 5 to 8 | 0 to +95 V, -95 to 0 V | yes | no |

Fields are `V`, `ORDER`, `ENABLE`, `IL` and `LABEL`. Setting several in one command applies the
module once, where separate commands would apply it once each. Asking for a field the bank does not
carry is refused rather than writing a key the board ignores, and the current limit is capped at 250
mA.

Every read and every set reports the channel's label, so a voltage is never shown without saying
which bias it belongs to. `bias list` covers every installed bias board, or one of them, skipping
channels the loaded ACF never defined:

```
$ bias list 10
MOD10 chan 1 LVLC V=2.3 ORDER=2 LABEL="Bias Gate"
MOD10 chan 2 LVLC V=3.3 ORDER=2 LABEL="Bias Power"
MOD10 chan 3 LVLC V=0.55 ORDER=2 LABEL="Diode Sub"
...
MOD10 chan 25 LVHC V=3.3 ORDER=3 ENABLE=1 IL=10 LABEL="PullUp"
MOD10 chan 26 LVHC V=0.0 ORDER=1 ENABLE=0 IL=50 LABEL="Misc 1"
```

The high-current channels carry the two extra fields, the low-current ones do not.

:::{note}
Values come from configuration memory, so they report what the board was asked for rather than a
measurement of what it is doing.
:::

## Clock channels

```
clock [ list [<mod>] | <channel> [ on | off | slewrate fast|slow <V/us> ] ]
```

`<channel>` is `<mod> <chan>` or the channel's `MODm/LABELi`, quoted when it contains spaces. A
clock channel is any pair of `MODm/LABELi` and `MODm/ENABLEi` keys in the loaded ACF, so Driver and
DriverX boards are handled alike. `on` and `off` write `MODm/ENABLEi` and apply the module. `slewrate`
writes `MODm/FASTSLEWRATEi` or `MODm/SLOWSLEWRATEi` (0.001 to 1000 V/us) and applies the module;
the reply shows the value it replaced, since a rate that named a constant no longer follows it.
To change every channel that uses a constant, write the constant with `config constant`.

```
$ clock "PhiDes Q1" off
MOD4 chan 2 ENABLE=0 FASTSLEWRATE=FASTSLEW SLOWSLEWRATE=100 LABEL="PhiDes Q1"
$ clock "PhiDes Q1" slewrate fast 300
MOD4 chan 2 ENABLE=0 FASTSLEWRATE=300 SLOWSLEWRATE=100 LABEL="PhiDes Q1" (was FASTSLEW)
$ clock list 4
MOD4 chan 1 ENABLE=1 FASTSLEWRATE=500 SLOWSLEWRATE=100 LABEL="VRstOn"
MOD4 chan 2 ENABLE=0 FASTSLEWRATE=300 SLOWSLEWRATE=100 LABEL="PhiDes Q1"
...
```

## Heater and sensor

For Archon **Heater** and **HeaterX** modules. Both require firmware to be loaded and a
sufficiently recent backplane.

### heater

```
heater <module> <A|B> [ <on|off> [target] | <target> | PID [<p> <i> <d>]
                        | RAMP [<on|off> [rate]] | ILIM [val] | INPUT [A|B|C] ]
```

| Form | Effect |
|---|---|
| `heater <module> <A\|B>` | Get enable state and target |
| `heater <module> <A\|B> <on\|off> [target]` | Set enable state, optionally the target |
| `heater <module> <A\|B> <target>` | Set the target |
| `heater <module> <A\|B> PID [<p> <i> <d>]` | Get or set the P, I and D terms, each 0 to 10000 |
| `heater <module> <A\|B> RAMP [<on\|off> [rate]]` | Get or set ramp enable and rate, 1 to 32767 |
| `heater <module> <A\|B> ILIM [val]` | Get or set the current limit, 0 to 10000 |
| `heater <module> <A\|B> INPUT [A\|B\|C]` | Get or set the input sensor. `C` requires HeaterX. |

The target range defaults to backplane-dependent limits, overridable with `HEATER_TARGET_MIN` and
`HEATER_TARGET_MAX` in degrees C. See [core keys](../configuration/core.md).

### sensor

```
sensor <module> <A|B|C> [ <current> | AVG [ <N> ] ]
```

| Form | Effect |
|---|---|
| `sensor <module> <A\|B\|C>` | Get the RTD excitation current in nanoamps |
| `sensor <module> <A\|B\|C> <current>` | Set it, 0 to 1600000 nA |
| `sensor <module> <A\|B\|C> AVG` | Get the digital averaging count |
| `sensor <module> <A\|B\|C> AVG <N>` | Set it, N in {1, 2, 4, 8, ... 256} |

Sensor `C` exists only on HeaterX modules.
