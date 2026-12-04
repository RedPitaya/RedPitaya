# rp-acquire

Captures the fast ADC inputs: waits for a trigger at most `--timeout`, returns a summary of every
input (levels, frequency, duty, a preview), writes the samples to a file (BIN v1 or CSV, or over
TCP to a host) or prints them. Built on rp-cli and librp through `../rp-scope-common`. The old
`acquire` and `acquire_p` are separate tools and stay as they were.

- Every capture starts from `rp_AcqReset`: what a web application or another tool left (averaging,
  filters, split mode, AXI) does not change it. It does not reset the generator.
- `--triggerN` arms every input by its own trigger (the split mode of `acquire_p`); the level goes
  into the comparator of the source input. The split mode is off again at the end.
- `--series --count N --interval T` captures N times, every capture with the FPGA clock at its
  trigger; `--out` writes one BIN file (the captures as blocks with the wait between them).
- `--trigger awg_pe` captures from the start of the generator (output 1); `rp-measure` uses it.
- `--axi` captures into the DMA memory (more than 16384 samples); the buffers go where no output
  plays from (`rp-generate --axi`).
- After a timeout or an interrupt the trigger is disarmed (no capture in the background).
- `--status` shows the acquisition registers, who holds the board and the DMA memory in use.
- It takes the `fast_adc` lock; E_BUSY while another program holds the board.

## Actions

| Action | What |
|---|---|
| `--capture` (default) | One capture (the default action) |
| `--series` | --count captures one after the other, each with the time of its trigger and a summary |
| `--status` | What the acquisition does now, from the FPGA registers; takes nothing |

## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Capture**

| Option | Value | What |
|---|---|---|
| `-n, --samples` | size (samples) 1..67108864, default 16384 | Samples per channel: up to 16384, with --axi up to the DMA buffer of the board |
| `--decimation` | uint 1..65536, default 1 | 1, 2, 4, 8, 16, 17 ... 65536: the sample rate is the ADC rate / decimation |
| `--channel` | 1\|2\|all | Inputs in the result and the file (all by default); every input is captured |
| `--averaging` | on\|off, default on | on: the decimation averages the samples; off: it takes every Nth (spikes stay visible) |
| `--bits16, --16bit` | flag | 16 bit samples (models that have the mode) |
| `--axi` | flag | Capture into the DMA buffer: more than 16384 samples |
| `--int` | flag | Wait for the trigger and the end by the interrupt instead of polling |

**Inputs**

| Option | Value | What |
|---|---|---|
| `--gain` | lv\|hv | Input range of every input: lv (1:1, about +-1 V) or hv (1:20, about +-20 V) |
| `--gain1` | lv\|hv | Input range of input 1 |
| `--gain2` | lv\|hv | Input range of input 2 |
| `--calibration` | bool, default True | Use the calibration of the board |
| `--equalization` | flag | Equalization filter in the FPGA (models with the filter) |
| `--shaping` | flag | Shaping filter in the FPGA (models with the filter) |
| `--bypass` | flag | Bypass the filters in the FPGA |

**Trigger**

| Option | Value | What |
|---|---|---|
| `-t, --trigger` | now\|ch1_pe\|ch1_ne\|ch1_ae\|ch2_pe\|ch2_ne\|ch2_ae\|ext_pe\|ext_ne\|ext_ae\|awg_pe\|awg_ne\|awg_ae, default now | What starts the capture: now, an input crossing --level (pe rising, ne falling, ae either), the external trigger (DIO0_P) or the start of the generator (awg) |
| `-l, --level` | float (V), default 0 | Trigger level of the input (or of the external trigger) |
| `--hysteresis` | float (V) 0..20 | Trigger hysteresis (librp default if not given) |
| `--pre_trigger, --pre-trigger` | size (samples), default 0 | Samples before the trigger in the capture (0: the capture starts at the trigger) |
| `--pre_trigger_time, --pre-trigger-time` | duration (s) | The same as a time before the trigger (rounded to samples) |
| `--debounce` | duration (s) 8e-09..0.008338 | Debouncer of the external trigger (librp default 500 us; the generator uses the same one) |
| `--trigger_out, --trigger-out` | adc\|off | adc: DIO0_N gives the trigger of the acquisition to another instrument or board; off: DIO0_N is a GPIO again |

**Split trigger**

| Option | Value | What |
|---|---|---|
| `--trigger1` | now\|ch1_pe\|ch1_ne\|ch1_ae\|ch2_pe\|ch2_ne\|ch2_ae\|ext_pe\|ext_ne\|ext_ae\|awg_pe\|awg_ne\|awg_ae | The trigger of input 1 alone (split trigger); only the inputs with one are captured |
| `--level1` | float (V) | Trigger level of --trigger1 (default 0) |
| `--trigger2` | now\|ch1_pe\|ch1_ne\|ch1_ae\|ch2_pe\|ch2_ne\|ch2_ae\|ext_pe\|ext_ne\|ext_ae\|awg_pe\|awg_ne\|awg_ae | The trigger of input 2 alone (split trigger); only the inputs with one are captured |
| `--level2` | float (V) | Trigger level of --trigger2 (default 0) |

**Series**

| Option | Value | What |
|---|---|---|
| `--count` | uint 1..1000000, default 10 | Captures of --series |
| `--interval` | duration (s) 0..3600, default 0 | The least time from the start of one capture of --series to the next (0: at once) |

**Other**

| Option | Value | What |
|---|---|---|
| `--timeout` | duration (s), default 10 | How long to wait before giving up with E_TIMEOUT: 500ms, 10s, 2min |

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
rp-acquire --json
```
16384 samples of every input now: levels, frequency, preview

```
rp-acquire -n 16384 --decimation 8 -t ch1_pe -l 0.1 --timeout 2s --json
```
Wait at most 2 s for a rising edge of input 1 at 0.1 V

```
rp-acquire --decimation 64 --out /root/cap.bin --json
```
Write the samples to a BIN file (rpsa_client -c converts it)

```
rp-acquire --trigger1 ch1_pe --level1 0.1 --trigger2 ch2_ne --level2 -0.1 --json
```
Each input by its own trigger (split trigger)

```
rp-acquire --axi --samples 1M --out tcp://192.168.1.10:9000 --json
```
A million samples per input into the DMA buffer, sent to a host

```
rp-acquire --series --count 20 -t ext_pe -n 2048 --out /root/series.bin --json
```
20 captures on the external trigger into one file

```
rp-acquire -t ch1_pe -l 0.2 --pre-trigger-time 10us --averaging off --json
```
10 us before the trigger, without averaging

```
rp-acquire --status --json
```
What the acquisition does now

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
