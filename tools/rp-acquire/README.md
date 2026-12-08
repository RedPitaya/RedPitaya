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

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `files[].path` | string |  | capture | The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out |
| `files[].format` | string |  | capture | bin (the BIN stream file of rpsa_client) or csv |
| `files[].size_bytes` | uint | B | capture | Bytes written or sent |
| `files[].sha256` | string or null |  | capture | SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256 |
| `files[].path` | string |  | series | The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out |
| `files[].format` | string |  | series | bin (the BIN stream file of rpsa_client) or csv |
| `files[].size_bytes` | uint | B | series | Bytes written or sent |
| `files[].sha256` | string or null |  | series | SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256 |
| `capture.samples` | uint | samples | capture | Samples per channel |
| `capture.decimation` | uint |  | capture | Decimation |
| `capture.rate_hz` | float | Hz | capture | Sample rate: ADC rate / decimation |
| `capture.trigger` | string or null |  | capture | Trigger source; null with split triggers (channels[].trigger) |
| `capture.level_v` | float or null | V | capture | Trigger level; null with split triggers or without a level (now, awg) |
| `capture.pre_trigger_samples` | uint | samples | capture | Samples before the trigger |
| `capture.axi` | bool |  | capture | Captured into the DMA buffer |
| `capture.bits16` | bool |  | capture | 16 bit samples |
| `capture.calibration` | bool |  | capture | The calibration of the board was used |
| `capture.split` | bool |  | capture | Split trigger: every input by its own --triggerN |
| `capture.averaging` | bool |  | capture | The decimation averages the samples (else it takes every Nth) |
| `channels[].channel` | uint |  | capture | Input |
| `channels[].gain` | string or null |  | capture | lv or hv; null on a model without the setting |
| `channels[].coupling` | string or null |  | capture | ac or dc; null on a model without the setting |
| `channels[].trigger` | string or null |  | capture | Its own trigger (split); null otherwise |
| `channels[].trigger_level_v` | float or null | V | capture | Its trigger level (split); null otherwise |
| `capture.waited_s` | float | s | capture | From the start of the acquisition to the end of the capture |
| `capture.trigger_time_ns` | uint or null | ns | capture | The FPGA clock at the trigger (since its start); null with split triggers |
| `channels[].waited_s` | float or null | s | capture | From the start to the end of its capture (split); null otherwise |
| `channels[].trigger_time_ns` | uint or null | ns | capture | The FPGA clock at its trigger (split); null otherwise |
| `channels[].samples` | uint | samples | capture | Samples of the capture |
| `channels[].min_v` | float | V | capture | Minimum |
| `channels[].max_v` | float | V | capture | Maximum |
| `channels[].mean_v` | float | V | capture | Mean (the DC part) |
| `channels[].rms_v` | float | V | capture | RMS with the DC part |
| `channels[].ac_rms_v` | float | V | capture | RMS without the DC part (standard deviation) |
| `channels[].peak_to_peak_v` | float | V | capture | Maximum - minimum |
| `channels[].clipped_samples` | uint | samples | capture | Samples at the end of the input range: the input is overloaded |
| `channels[].level_v` | float | V | capture | The level of the crossings (the middle of min..max unless given) |
| `channels[].hysteresis_v` | float | V | capture | Hysteresis of the crossings (10 % of peak-to-peak) |
| `channels[].rising_edges` | uint |  | capture | Rising crossings of the level |
| `channels[].falling_edges` | uint |  | capture | Falling crossings of the level |
| `channels[].frequency_hz` | float or null | Hz | capture | From the whole periods between the rising crossings; null under two crossings |
| `channels[].periods` | uint |  | capture | Whole periods of the frequency estimate |
| `channels[].period_jitter_s` | float or null | s | capture | Standard deviation of the periods: small for a signal, large for noise; null under three crossings |
| `channels[].duty_pct` | float or null | % | capture | The time above the level over the whole periods; null under two crossings |
| `channels[].preview.min_v[]` | float | V | capture | Preview: the minimum of each of up to 200 equal bins of the capture |
| `channels[].preview.max_v[]` | float | V | capture | Preview: the maximum of each bin |
| `channels[].preview.bin_s` | float or null | s | capture | The length of a preview bin; null if the rate is not known |
| `capture.samples` | uint | samples | series | Samples per channel |
| `capture.decimation` | uint |  | series | Decimation |
| `capture.rate_hz` | float | Hz | series | Sample rate: ADC rate / decimation |
| `capture.trigger` | string or null |  | series | Trigger source; null with split triggers (channels[].trigger) |
| `capture.level_v` | float or null | V | series | Trigger level; null with split triggers or without a level (now, awg) |
| `capture.pre_trigger_samples` | uint | samples | series | Samples before the trigger |
| `capture.axi` | bool |  | series | Captured into the DMA buffer |
| `capture.bits16` | bool |  | series | 16 bit samples |
| `capture.calibration` | bool |  | series | The calibration of the board was used |
| `capture.split` | bool |  | series | Split trigger: every input by its own --triggerN |
| `capture.averaging` | bool |  | series | The decimation averages the samples (else it takes every Nth) |
| `channels[].channel` | uint |  | series | Input |
| `channels[].gain` | string or null |  | series | lv or hv; null on a model without the setting |
| `channels[].coupling` | string or null |  | series | ac or dc; null on a model without the setting |
| `channels[].trigger` | string or null |  | series | Its own trigger (split); null otherwise |
| `channels[].trigger_level_v` | float or null | V | series | Its trigger level (split); null otherwise |
| `capture.count` | uint |  | series | Captures |
| `capture.interval_s` | float | s | series | The least time from the start of one capture to the next |
| `series[].index` | uint |  | series | 0, 1, ... |
| `series[].trigger_time_ns` | uint | ns | series | The FPGA clock at its trigger |
| `series[].trigger_offset_s` | float | s | series | Its trigger after the trigger of the first capture |
| `series[].waited_s` | float | s | series | From its start to its end |
| `series[].channels[].channel` | uint |  | series | Input |
| `series[].channels[].samples` | uint | samples | series | Samples of the capture |
| `series[].channels[].min_v` | float | V | series | Minimum |
| `series[].channels[].max_v` | float | V | series | Maximum |
| `series[].channels[].mean_v` | float | V | series | Mean (the DC part) |
| `series[].channels[].rms_v` | float | V | series | RMS with the DC part |
| `series[].channels[].ac_rms_v` | float | V | series | RMS without the DC part (standard deviation) |
| `series[].channels[].peak_to_peak_v` | float | V | series | Maximum - minimum |
| `series[].channels[].clipped_samples` | uint | samples | series | Samples at the end of the input range: the input is overloaded |
| `series[].channels[].level_v` | float | V | series | The level of the crossings (the middle of min..max unless given) |
| `series[].channels[].hysteresis_v` | float | V | series | Hysteresis of the crossings (10 % of peak-to-peak) |
| `series[].channels[].rising_edges` | uint |  | series | Rising crossings of the level |
| `series[].channels[].falling_edges` | uint |  | series | Falling crossings of the level |
| `series[].channels[].frequency_hz` | float or null | Hz | series | From the whole periods between the rising crossings; null under two crossings |
| `series[].channels[].periods` | uint |  | series | Whole periods of the frequency estimate |
| `series[].channels[].period_jitter_s` | float or null | s | series | Standard deviation of the periods: small for a signal, large for noise; null under three crossings |
| `series[].channels[].duty_pct` | float or null | % | series | The time above the level over the whole periods; null under two crossings |
| `series[].channels[].preview.min_v[]` | float | V | series | Preview: the minimum of each of up to 200 equal bins of the capture |
| `series[].channels[].preview.max_v[]` | float | V | series | Preview: the maximum of each bin |
| `series[].channels[].preview.bin_s` | float or null | s | series | The length of a preview bin; null if the rate is not known |
| `image` | string or null |  | status | The FPGA image (loaded_fpga.inf); null if none |
| `busy_by` | string or null |  | status | Who holds the acquisition: a web application, a server, a tool, a lease; null if free |
| `acquisition.trigger_source` | string or null |  | status | The armed trigger source of input 1: disabled, now, ch1_pe, ...; null without v0.94 |
| `acquisition.trigger_state` | string or null |  | status | waiting or triggered; null without v0.94 |
| `acquisition.split` | bool or null |  | status | The split trigger mode is on; null without v0.94 |
| `acquisition.decimation` | uint or null |  | status | Decimation of input 1; null without v0.94 |
| `acquisition.averaging` | bool or null |  | status | Averaging of the decimation; null without v0.94 |
| `acquisition.buffer_full` | bool or null |  | status | The buffer holds a whole capture after the trigger; null without v0.94 |
| `acquisition.trigger_out` | string or null |  | status | What DIO0_N gives: adc, dac or off; null without v0.94 |
| `dma[].user` | string |  | status | input (an AXI capture) or output (rp-generate --axi) |
| `dma[].channel` | uint |  | status | Its input or output |
| `dma[].start` | uint |  | status | The first byte address |
| `dma[].end` | uint |  | status | The address after the last byte |
