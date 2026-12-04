# rp-measure

Stimulus -> response in one call: an output generates the stimulus, the inputs are captured from
its start, and every input gets the amplitude and phase at the stimulus frequency (a DFT over whole
periods), the gain and phase shift against the reference and the delay. Built on rp-cli and the
same code as rp-generate and rp-acquire (`../rp-scope-common`). Frequency sweeps (Bode plots) are
the job of `bode`.

- The capture waits for the trigger of the generator, then the output starts: sample `pre` is the
  start of the stimulus. The FPGA gives that trigger from output 1 only: with `--channel 2` output 1
  restarts together with it (a warning if it was on; E_PARAM if it waits for an external trigger).
- The reference is the given sine (`--reference nominal`, the default) or a measured input
  (`--reference N`, e.g. output 1 looped to input 1): the latter takes out the path of the board.
- The delay: for a sine the time its phase lags the reference (within half a period, a lead is negative); for another
  waveform the 50 % point of the first move of the input.
- The decimation is chosen for `--periods` (10) in `--samples` (16384) unless given.
- The output is off afterwards (amplitude and offset 0) unless `--keep`; the state file of
  rp-generate is updated, so `rp-generate --status` knows.
- It takes the `fast_dac` and `fast_adc` locks.


## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Stimulus**

| Option | Value | What |
|---|---|---|
| `-c, --channel` | 1\|2, default 1 | The output of the stimulus |
| `-w, --wave` | sine\|square\|triangle\|ramp_up\|ramp_down, default sine | Waveform |
| `-f, --freq` | float (Hz) 0..62500000 | Frequency of the stimulus |
| `-a, --amplitude` | float (Vpp) 0..2 | Peak-to-peak amplitude |
| `--offset` | float (V) -1..1, default 0 | DC offset |
| `--phase` | float (deg) -360..360, default 0 | Phase of the stimulus at its start |
| `--burst_count, --burst-count` | uint 1..65535 | Periods of one burst instead of a continuous signal |
| `--keep` | flag | Leave the output on afterwards (else amplitude and offset 0, off) |

**Inputs**

| Option | Value | What |
|---|---|---|
| `-i, --input` | 1\|2\|all | Inputs to measure (all by default) |
| `--reference` | nominal\|1\|2, default nominal | Gain and phase against: nominal (the given sine) or input N (a measured stimulus, e.g. a loop of the output) |
| `--gain` | lv\|hv | Input range of every input: lv (1:1) or hv (1:20) |
| `--gain1` | lv\|hv | Input range of input 1 |
| `--gain2` | lv\|hv | Input range of input 2 |
| `--calibration` | bool, default True | Use the calibration of the board (outputs and inputs) |

**Capture**

| Option | Value | What |
|---|---|---|
| `--periods` | uint 2..10000, default 10 | Periods of the stimulus the capture holds at least: the decimation is chosen for it (without --decimation) |
| `-n, --samples` | size (samples) 16..16384, default 16384 | Samples per input |
| `--decimation` | uint 1..65536 | 1, 2, 4, 8, 16, 17 ... 65536 (chosen from --periods if not given) |
| `--pre_trigger_time, --pre-trigger-time` | duration (s) | Time before the start of the stimulus in the capture |

**Other**

| Option | Value | What |
|---|---|---|
| `--timeout` | duration (s), default 5 | How long to wait before giving up with E_TIMEOUT: 500ms, 10s, 2min |

**Output**

| Option | Value | What |
|---|---|---|
| `--out` | path | Write the data to this file on the board (whole or not at all), or send it to a host: tcp://HOST:PORT. Without it the result has only the summary |
| `--format` | bin\|csv | Format of --out (bin, csv); by default from the extension, else bin |
| `--force` | flag | Replace a file that is there |
| `--sha256` | flag | Compute the SHA-256 of the data (files[].sha256; slower: 38 MB/s on the board) |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
rp-measure -c 1 -f 10k -a 1 --json
```
A 10 kHz sine on output 1: gain, phase and delay of every input

```
rp-measure -c 1 -f 1k -a 0.5 --reference 1 --input 2 --json
```
Input 2 against input 1 (output 1 looped to input 1)

```
rp-measure -c 2 -w square -f 100k -a 1 --burst-count 1 --pre-trigger-time 2us --json
```
The delay of one square period

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_GENERIC | See the error message. |
| 2 | E_PARAM | Check the options: run the tool with --help or --describe. |
| 3 | E_RANGE | The value is out of range for this board model: see details.range. |
| 4 | E_BUSY | The device is used by another application or process: see details.owner. |
| 5 | E_TIMEOUT | The event did not happen in time: increase --timeout or check the signal. |
| 6 | E_HW | Hardware or driver error: see details.call. |
| 7 | E_UNSUPPORTED | This board model does not have the function: see 'profiles --json'. |
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).
