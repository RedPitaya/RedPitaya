# bode

Bode analyzer from the console: output 1 drives a sine, IN1 measures the stimulus and IN2 the
response; for each frequency of a sweep it prints the gain (dB) and the phase (deg) of IN2
against IN1. Built on rp-cli (`--json`, `--describe`, exit codes) and librpapp (bodeApp).

- Wiring: OUT1 -> device under test -> IN2, and OUT1 -> IN1 (a T or a second cable). For the
  calibration (`--calibrate`, old `-calib`) connect OUT1 to both inputs directly.
- The sweep runs from the start to the stop frequency in `--steps` points, logarithmic or linear,
  with the arithmetic of the old tool. Each point measures 8 periods; `--averaging` measurements
  are averaged (the gain in dB, the phase of the last one, as before).
- The calibration file (`/tmp/ba_calib.data`, as the web Bode analyzer) is used when it exists;
  `--calibrate` writes it only after a whole sweep.
- `--out FILE` writes the points as CSV (frequency_hz, gain_db, phase_deg).
- It takes the `fast_dac` and `fast_adc` locks and ends with E_BUSY while a web application, a
  server or another tool holds the board. Ctrl-C (SIGINT/SIGTERM) stops before the next point,
  with the output off.

## Positional form (unchanged)

```
bode CHANNEL AMPLITUDE DC_BIAS AVERAGING STEPS START_FREQ STOP_FREQ SCALE PROBE
bode -calib
```

Every argument is required, SCALE is 0 (linear) or 1 (log). As before the output is always OUT1
(the channel argument is checked but not used), the text goes to the console, the exit code is 1
after a sweep and 255 after an error of the arguments. Any argument that starts with `--` selects
the named form described below.


## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Sweep**

| Option | Value | What |
|---|---|---|
| `--start_freq, --start-freq` | float (Hz) 1..62500000 | Lower frequency of the sweep |
| `--stop_freq, --stop-freq` | float (Hz) 1..62500000 | Upper frequency of the sweep (not below the lower one) |
| `--steps` | uint 2..10000, default 50 | Points of the sweep, both limits included |
| `--scale` | log\|lin, default log | Spacing of the points: logarithmic or linear |
| `--averaging` | uint 1..10000, default 1 | Measurements per point; their gains in dB are averaged, the phase is the one of the last |

**Stimulus**

| Option | Value | What |
|---|---|---|
| `--amplitude` | float (V) 0..1, default 0.5 | Peak amplitude of the sine on output 1 (1 V: 2 Vpp) |
| `--offset, --dc-bias` | float (V) -1..1, default 0 | DC bias of the sine; \|amplitude\| + \|offset\| within the output range |

**Inputs**

| Option | Value | What |
|---|---|---|
| `--probe` | uint 1..1000, default 1 | Attenuation of the probes on both inputs (1 or 10 ...) |

**Calibration**

| Option | Value | What |
|---|---|---|
| `--calibration` | bool, default True | Subtract the correction of /tmp/ba_calib.data (if there is one) |
| `--calibrate` | flag | Calibration sweep: OUT1 to IN1 and IN2 directly; the raw response replaces /tmp/ba_calib.data at the end (as bode -calib) |

**Output**

| Option | Value | What |
|---|---|---|
| `--out` | path | Write the data to this file on the board (whole or not at all), or send it to a host: tcp://HOST:PORT. Without it the result has only the summary |
| `--format` | csv | Format of --out (csv); by default from the extension, else csv |
| `--force` | flag | Replace a file that is there |
| `--sha256` | flag | Compute the SHA-256 of the data (files[].sha256; slower: 38 MB/s on the board) |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
bode --start-freq 1k --stop-freq 1M --steps 20 --json
```
20 points from 1kHz to 1MHz, logarithmic

```
bode --start-freq 100 --stop-freq 10k --steps 10 --scale lin --amplitude 0.2 --averaging 4 --json
```
Linear, 0.2 V, 4 measurements per point

```
bode --start-freq 1k --stop-freq 1M --steps 50 --out /tmp/bode.csv --json
```
The table into a CSV file

```
bode --start-freq 1k --stop-freq 1M --steps 100 --calibrate
```
Calibration: OUT1 looped to IN1 and IN2

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_GENERIC | See the error message. |
| 2 | E_PARAM | Check the options: run the tool with --help or --describe. |
| 3 | E_RANGE | The value is out of range for this board model: see details.range. |
| 4 | E_BUSY | The device is used by another application or process: see details.owner. |
| 6 | E_HW | Hardware or driver error: see details.call. |
| 7 | E_UNSUPPORTED | This board model does not have the function: see 'profiles --json'. |
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `files[].path` | string |  |  | The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out |
| `files[].format` | string |  |  | bin (the BIN stream file of rpsa_client) or csv |
| `files[].size_bytes` | uint | B |  | Bytes written or sent |
| `files[].sha256` | string or null |  |  | SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256 |
| `stimulus.channel` | uint |  |  | The output of the stimulus (always 1) |
| `stimulus.amplitude_v` | float | V |  | Peak amplitude |
| `stimulus.offset_v` | float | V |  | DC bias |
| `sweep.start_hz` | float | Hz |  | Lower frequency |
| `sweep.stop_hz` | float | Hz |  | Upper frequency |
| `sweep.steps` | uint |  |  | Points asked for |
| `sweep.scale` | string |  |  | log or lin |
| `sweep.averaging` | uint |  |  | Measurements per point |
| `sweep.probe` | uint |  |  | Attenuation of the probes |
| `sweep.periods` | uint |  |  | Periods of the stimulus per capture |
| `sweep.calibration` | string |  |  | used (the correction of /tmp/ba_calib.data subtracted), missing (no file), off (--no-calibration), written (--calibrate) |
| `sweep.skipped_points` | uint |  |  | Points left out: no measurement of theirs gave a number (no signal on an input) |
| `points[].frequency_hz` | float | Hz |  | Frequency of the point |
| `points[].gain_db` | float or null | dB |  | Gain IN2/IN1 (corrected unless --calibrate); null if not a number |
| `points[].phase_deg` | float or null | deg |  | Phase IN2 - IN1 (corrected unless --calibrate); null if not a number |
