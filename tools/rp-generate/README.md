# rp-generate

Generates a signal on the fast DAC outputs, shows what they generate and stops them. Built on
rp-cli (`--json`, `--describe`, exit codes) and librp through the layer in `../rp-scope-common`.
The old `generate` (the positional form of the production scripts) is a separate tool and stays
as it was.

- The generator keeps running after rp-generate ends; `--stop` sets amplitude and offset to 0 and
  turns the output off (a disabled output keeps its DC offset otherwise).
- `--status` compares the state file `/run/redpitaya/rp-generate/ch<N>` (written by rp-generate and
  rp-measure) with the registers: `on`, `off`, `ready` (set with `--no-start`), `changed_elsewhere`
  (the SCPI server or a web application changed it), `unknown`.
- Two outputs with different settings start together: set each with `--no-start`, then
  `--start --sync` (one register write turns both on, both restart in phase).
- `--trigger-now` starts the bursts of an internal trigger again.
- `--init-level`/`--last-level` are output levels (the FPGA adds the offset; rp-generate passes
  level - offset). On the SIGNALlab 250-12 the output stays at the offset before the first trigger.
- `--arb-file` takes a CSV of volts (one value per line) or a BIN v1 file (its first channel, by its
  scale); up to 16384 samples, or longer from the DMA memory with `--axi` (repeated to a multiple
  of 0x80 bytes, `--freq` through the decimation; the memory stays taken until `--stop`). The DMA
  memory is shared with `rp-acquire --axi`: the FPGA registers say which part is in use.
- It takes the `fast_dac` lock and ends with E_BUSY while a web application, the SCPI server, the
  streaming server, another tool or a lease holds the board.

## Actions

| Action | What |
|---|---|
| `--set` (default) | Set the channel and turn it on (the default action) |
| `--status` | Show what the outputs generate (all channels by default) |
| `--stop` | Turn the outputs off: amplitude and offset 0 (all channels by default) |
| `--start` | Turn on the outputs set with --no-start (all such channels by default) |
| `--trigger-now` | Trigger the outputs once more from the program: the bursts of an internal trigger start again (all channels by default) |

## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Signal**

| Option | Value | What |
|---|---|---|
| `-c, --channel` | 1\|2\|all | Output (all: every one) |
| `-w, --wave` | sine\|square\|triangle\|ramp_up\|ramp_down\|dc\|dc_neg\|pwm\|sweep\|noise\|arbitrary, default sine | Waveform |
| `--arb` | string | A signal of the ARB manager, for --wave arbitrary |
| `--arb_file, --arb-file` | path | An arbitrary waveform in volts: CSV with one value per line, or BIN v1 (its first channel in volts); up to 16384 samples, played --freq times a second; the amplitude comes from the file |
| `-f, --freq` | float (Hz) 0..62500000 | Frequency; the start of a sweep |
| `-a, --amplitude` | float (Vpp) 0..2 | Peak-to-peak amplitude; half the limit into 50 Ohm |
| `--offset` | float (V) -1..1, default 0 | DC offset; \|amplitude\|/2 + \|offset\| within the limit |
| `--phase` | float (deg) -360..360 | Phase |
| `--duty` | float (%) 0..100 | Duty cycle of --wave pwm |
| `--rise_time, --rise-time` | duration (s) | Rise time of the edges (models that set it) |
| `--fall_time, --fall-time` | duration (s) | Fall time of the edges (models that set it) |
| `--load` | hiz\|50ohm | The load the amplitude is for (models with the setting) |
| `--gain` | x1\|x5 | Output gain (models with the x5 gain) |
| `--sweep_to, --sweep-to` | float (Hz) 0..62500000 | The end frequency of --wave sweep |
| `--sweep_mode, --sweep-mode` | linear\|log | Sweep mode |
| `--sweep_dir, --sweep-dir` | normal\|up_down | Sweep direction |
| `--burst_count, --burst-count` | uint 1..65535 | Periods in a burst: burst mode |
| `--burst_repetitions, --burst-repetitions` | uint 1..65536 | Bursts; 65536: endless |
| `--burst_period, --burst-period` | duration (s) 1e-06..4 | From the start of one burst to the next |
| `--axi` | flag | Play --arb-file from the DMA memory: longer than 16384 samples, continuously; --freq is the repetition rate of the file (the nearest the decimation of the DAC rate gives); the memory stays taken until --stop |
| `--init_level, --init-level` | float (V) -1..1 | The level of the output before the signal starts, e.g. while it waits for an external trigger (default: the offset) |
| `--last_level, --last-level` | float (V) -1..1 | The level after the bursts (default: the offset) |
| `--hold_last, --hold-last` | flag | After the bursts hold the last sample of the waveform |
| `--trigger` | internal\|ext_pe\|ext_ne, default internal | What starts the signal; internal: at once and on --trigger-now |
| `--debounce` | duration (s) 8e-09..0.008338 | Debouncer of the external trigger (both outputs; librp default 500 us) |
| `--trigger_out, --trigger-out` | dac\|off | dac: DIO0_N gives the trigger of the generator to another instrument or board; off: DIO0_N is a GPIO again |
| `--temp_protection, --temp-protection` | on\|off | Turn the output off when the DAC overheats (250-12) |
| `--no_start, --no-start` | flag | Set the output and leave it off: --start turns it on |
| `--sync` | flag | --start: turn both outputs on with one register write and restart them in phase |
| `--calibration` | bool, default True | Use the calibration of the board |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
rp-generate --channel 1 --freq 1k --amplitude 1 --json
```
A 1 kHz sine of 1 Vpp on output 1

```
rp-generate -c 2 -w square -f 10k -a 500m --offset 0.25
```
A square wave with an offset

```
rp-generate -c 1 -w sweep -f 1k --sweep-to 100k --sweep-mode log -a 1
```
A logarithmic sweep

```
rp-generate -c 1 -f 1M -a 1 --burst-count 3 --burst-period 1ms
```
Bursts of 3 periods every millisecond

```
rp-generate --trigger-now -c 1
```
Repeat the bursts of output 1

```
rp-generate -c 1 -f 10k -a 1 --burst-count 1 --trigger ext_pe --debounce 1us --init-level 0 --last-level 0
```
One period on every rising edge of the external trigger

```
rp-generate -c 1 --arb-file pulse.csv -f 1k --trigger-out dac
```
A waveform from a file, its trigger on DIO0_N

```
rp-generate -c 1 -f 1k -a 1 --no-start
```
Set output 1 and leave it off (output 2 the same way)

```
rp-generate --start -c all --sync
```
Then turn both on together

```
rp-generate --status --json
```
What the outputs generate now

```
rp-generate --stop
```
Turn every output off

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
| `channels[].channel` | uint |  | set | Output 1 or 2 |
| `channels[].enabled` | bool or null |  | set | The output is on (the FPGA register); null if the v0.94 image is not loaded |
| `channels[].state` | string |  | set | on, off; ready: set with --no-start, waits for rp-generate --start; changed_elsewhere: the registers do not match what rp-generate set (the SCPI server or a web application changed it); unknown: not set by rp-generate since the boot, or the image is not v0.94 |
| `channels[].waveform` | string or null |  | set | sine, square, triangle, ramp_up, ramp_down, dc, dc_neg, pwm, sweep, noise, arbitrary |
| `channels[].arb` | string or null |  | set | The ARB signal or the file (--arb-file) of an arbitrary waveform |
| `channels[].frequency_hz` | float or null | Hz | set | Frequency (the start of a sweep) |
| `channels[].sweep_to_hz` | float or null | Hz | set | The end frequency of a sweep |
| `channels[].sweep_mode` | string or null |  | set | linear or log |
| `channels[].sweep_dir` | string or null |  | set | normal or up_down |
| `channels[].amplitude_vpp` | float or null | Vpp | set | Peak-to-peak amplitude |
| `channels[].offset_v` | float or null | V | set | DC offset |
| `channels[].phase_deg` | float or null | deg | set | Phase |
| `channels[].duty_pct` | float or null | % | set | Duty cycle of pwm |
| `channels[].rise_time_s` | float or null | s | set | Rise time of the edges |
| `channels[].fall_time_s` | float or null | s | set | Fall time of the edges |
| `channels[].load` | string or null |  | set | hiz or 50ohm (models with the load setting) |
| `channels[].gain` | string or null |  | set | x1 or x5 (models with the x5 gain) |
| `channels[].trigger` | string or null |  | set | internal, ext_pe, ext_ne |
| `channels[].burst_count` | uint or null |  | set | Periods in a burst; null: continuous |
| `channels[].burst_repetitions` | uint or null |  | set | Bursts; 65536: endless |
| `channels[].burst_period_s` | float or null | s | set | From the start of one burst to the next |
| `channels[].init_level_v` | float or null | V | set | The level before the signal starts |
| `channels[].last_level_v` | float or null | V | set | The level after the bursts |
| `channels[].hold_last` | bool or null |  | set | After the bursts the output holds the last sample of the waveform |
| `channels[].debounce_s` | float or null | s | set | The debouncer of the external trigger (both outputs) |
| `channels[].temp_protection` | bool or null |  | set | The output turns off when the DAC overheats (250-12) |
| `channels[].temp_alarm` | bool or null |  | set | The DAC has overheated since the alarm was reset (250-12; status only) |
| `channels[].axi` | bool or null |  | set | The waveform plays from the DMA memory (--axi) |
| `channels[].calibration` | bool or null |  | set | The calibration of the board was used |
| `channels[].set_by` | string or null |  | set | Who set it last: rp-generate and its pid |
| `channels[].set_at` | int or null |  | set | When it was set (unix time) |
| `channels[].channel` | uint |  | status | Output 1 or 2 |
| `channels[].enabled` | bool or null |  | status | The output is on (the FPGA register); null if the v0.94 image is not loaded |
| `channels[].state` | string |  | status | on, off; ready: set with --no-start, waits for rp-generate --start; changed_elsewhere: the registers do not match what rp-generate set (the SCPI server or a web application changed it); unknown: not set by rp-generate since the boot, or the image is not v0.94 |
| `channels[].waveform` | string or null |  | status | sine, square, triangle, ramp_up, ramp_down, dc, dc_neg, pwm, sweep, noise, arbitrary |
| `channels[].arb` | string or null |  | status | The ARB signal or the file (--arb-file) of an arbitrary waveform |
| `channels[].frequency_hz` | float or null | Hz | status | Frequency (the start of a sweep) |
| `channels[].sweep_to_hz` | float or null | Hz | status | The end frequency of a sweep |
| `channels[].sweep_mode` | string or null |  | status | linear or log |
| `channels[].sweep_dir` | string or null |  | status | normal or up_down |
| `channels[].amplitude_vpp` | float or null | Vpp | status | Peak-to-peak amplitude |
| `channels[].offset_v` | float or null | V | status | DC offset |
| `channels[].phase_deg` | float or null | deg | status | Phase |
| `channels[].duty_pct` | float or null | % | status | Duty cycle of pwm |
| `channels[].rise_time_s` | float or null | s | status | Rise time of the edges |
| `channels[].fall_time_s` | float or null | s | status | Fall time of the edges |
| `channels[].load` | string or null |  | status | hiz or 50ohm (models with the load setting) |
| `channels[].gain` | string or null |  | status | x1 or x5 (models with the x5 gain) |
| `channels[].trigger` | string or null |  | status | internal, ext_pe, ext_ne |
| `channels[].burst_count` | uint or null |  | status | Periods in a burst; null: continuous |
| `channels[].burst_repetitions` | uint or null |  | status | Bursts; 65536: endless |
| `channels[].burst_period_s` | float or null | s | status | From the start of one burst to the next |
| `channels[].init_level_v` | float or null | V | status | The level before the signal starts |
| `channels[].last_level_v` | float or null | V | status | The level after the bursts |
| `channels[].hold_last` | bool or null |  | status | After the bursts the output holds the last sample of the waveform |
| `channels[].debounce_s` | float or null | s | status | The debouncer of the external trigger (both outputs) |
| `channels[].temp_protection` | bool or null |  | status | The output turns off when the DAC overheats (250-12) |
| `channels[].temp_alarm` | bool or null |  | status | The DAC has overheated since the alarm was reset (250-12; status only) |
| `channels[].axi` | bool or null |  | status | The waveform plays from the DMA memory (--axi) |
| `channels[].calibration` | bool or null |  | status | The calibration of the board was used |
| `channels[].set_by` | string or null |  | status | Who set it last: rp-generate and its pid |
| `channels[].set_at` | int or null |  | status | When it was set (unix time) |
| `channels[].channel` | uint |  | stop | Output 1 or 2 |
| `channels[].enabled` | bool or null |  | stop | The output is on (the FPGA register); null if the v0.94 image is not loaded |
| `channels[].state` | string |  | stop | on, off; ready: set with --no-start, waits for rp-generate --start; changed_elsewhere: the registers do not match what rp-generate set (the SCPI server or a web application changed it); unknown: not set by rp-generate since the boot, or the image is not v0.94 |
| `channels[].waveform` | string or null |  | stop | sine, square, triangle, ramp_up, ramp_down, dc, dc_neg, pwm, sweep, noise, arbitrary |
| `channels[].arb` | string or null |  | stop | The ARB signal or the file (--arb-file) of an arbitrary waveform |
| `channels[].frequency_hz` | float or null | Hz | stop | Frequency (the start of a sweep) |
| `channels[].sweep_to_hz` | float or null | Hz | stop | The end frequency of a sweep |
| `channels[].sweep_mode` | string or null |  | stop | linear or log |
| `channels[].sweep_dir` | string or null |  | stop | normal or up_down |
| `channels[].amplitude_vpp` | float or null | Vpp | stop | Peak-to-peak amplitude |
| `channels[].offset_v` | float or null | V | stop | DC offset |
| `channels[].phase_deg` | float or null | deg | stop | Phase |
| `channels[].duty_pct` | float or null | % | stop | Duty cycle of pwm |
| `channels[].rise_time_s` | float or null | s | stop | Rise time of the edges |
| `channels[].fall_time_s` | float or null | s | stop | Fall time of the edges |
| `channels[].load` | string or null |  | stop | hiz or 50ohm (models with the load setting) |
| `channels[].gain` | string or null |  | stop | x1 or x5 (models with the x5 gain) |
| `channels[].trigger` | string or null |  | stop | internal, ext_pe, ext_ne |
| `channels[].burst_count` | uint or null |  | stop | Periods in a burst; null: continuous |
| `channels[].burst_repetitions` | uint or null |  | stop | Bursts; 65536: endless |
| `channels[].burst_period_s` | float or null | s | stop | From the start of one burst to the next |
| `channels[].init_level_v` | float or null | V | stop | The level before the signal starts |
| `channels[].last_level_v` | float or null | V | stop | The level after the bursts |
| `channels[].hold_last` | bool or null |  | stop | After the bursts the output holds the last sample of the waveform |
| `channels[].debounce_s` | float or null | s | stop | The debouncer of the external trigger (both outputs) |
| `channels[].temp_protection` | bool or null |  | stop | The output turns off when the DAC overheats (250-12) |
| `channels[].temp_alarm` | bool or null |  | stop | The DAC has overheated since the alarm was reset (250-12; status only) |
| `channels[].axi` | bool or null |  | stop | The waveform plays from the DMA memory (--axi) |
| `channels[].calibration` | bool or null |  | stop | The calibration of the board was used |
| `channels[].set_by` | string or null |  | stop | Who set it last: rp-generate and its pid |
| `channels[].set_at` | int or null |  | stop | When it was set (unix time) |
| `channels[].channel` | uint |  | start | Output 1 or 2 |
| `channels[].enabled` | bool or null |  | start | The output is on (the FPGA register); null if the v0.94 image is not loaded |
| `channels[].state` | string |  | start | on, off; ready: set with --no-start, waits for rp-generate --start; changed_elsewhere: the registers do not match what rp-generate set (the SCPI server or a web application changed it); unknown: not set by rp-generate since the boot, or the image is not v0.94 |
| `channels[].waveform` | string or null |  | start | sine, square, triangle, ramp_up, ramp_down, dc, dc_neg, pwm, sweep, noise, arbitrary |
| `channels[].arb` | string or null |  | start | The ARB signal or the file (--arb-file) of an arbitrary waveform |
| `channels[].frequency_hz` | float or null | Hz | start | Frequency (the start of a sweep) |
| `channels[].sweep_to_hz` | float or null | Hz | start | The end frequency of a sweep |
| `channels[].sweep_mode` | string or null |  | start | linear or log |
| `channels[].sweep_dir` | string or null |  | start | normal or up_down |
| `channels[].amplitude_vpp` | float or null | Vpp | start | Peak-to-peak amplitude |
| `channels[].offset_v` | float or null | V | start | DC offset |
| `channels[].phase_deg` | float or null | deg | start | Phase |
| `channels[].duty_pct` | float or null | % | start | Duty cycle of pwm |
| `channels[].rise_time_s` | float or null | s | start | Rise time of the edges |
| `channels[].fall_time_s` | float or null | s | start | Fall time of the edges |
| `channels[].load` | string or null |  | start | hiz or 50ohm (models with the load setting) |
| `channels[].gain` | string or null |  | start | x1 or x5 (models with the x5 gain) |
| `channels[].trigger` | string or null |  | start | internal, ext_pe, ext_ne |
| `channels[].burst_count` | uint or null |  | start | Periods in a burst; null: continuous |
| `channels[].burst_repetitions` | uint or null |  | start | Bursts; 65536: endless |
| `channels[].burst_period_s` | float or null | s | start | From the start of one burst to the next |
| `channels[].init_level_v` | float or null | V | start | The level before the signal starts |
| `channels[].last_level_v` | float or null | V | start | The level after the bursts |
| `channels[].hold_last` | bool or null |  | start | After the bursts the output holds the last sample of the waveform |
| `channels[].debounce_s` | float or null | s | start | The debouncer of the external trigger (both outputs) |
| `channels[].temp_protection` | bool or null |  | start | The output turns off when the DAC overheats (250-12) |
| `channels[].temp_alarm` | bool or null |  | start | The DAC has overheated since the alarm was reset (250-12; status only) |
| `channels[].axi` | bool or null |  | start | The waveform plays from the DMA memory (--axi) |
| `channels[].calibration` | bool or null |  | start | The calibration of the board was used |
| `channels[].set_by` | string or null |  | start | Who set it last: rp-generate and its pid |
| `channels[].set_at` | int or null |  | start | When it was set (unix time) |
| `channels[].channel` | uint |  | trigger_now | Output 1 or 2 |
| `channels[].enabled` | bool or null |  | trigger_now | The output is on (the FPGA register); null if the v0.94 image is not loaded |
| `channels[].state` | string |  | trigger_now | on, off; ready: set with --no-start, waits for rp-generate --start; changed_elsewhere: the registers do not match what rp-generate set (the SCPI server or a web application changed it); unknown: not set by rp-generate since the boot, or the image is not v0.94 |
| `channels[].waveform` | string or null |  | trigger_now | sine, square, triangle, ramp_up, ramp_down, dc, dc_neg, pwm, sweep, noise, arbitrary |
| `channels[].arb` | string or null |  | trigger_now | The ARB signal or the file (--arb-file) of an arbitrary waveform |
| `channels[].frequency_hz` | float or null | Hz | trigger_now | Frequency (the start of a sweep) |
| `channels[].sweep_to_hz` | float or null | Hz | trigger_now | The end frequency of a sweep |
| `channels[].sweep_mode` | string or null |  | trigger_now | linear or log |
| `channels[].sweep_dir` | string or null |  | trigger_now | normal or up_down |
| `channels[].amplitude_vpp` | float or null | Vpp | trigger_now | Peak-to-peak amplitude |
| `channels[].offset_v` | float or null | V | trigger_now | DC offset |
| `channels[].phase_deg` | float or null | deg | trigger_now | Phase |
| `channels[].duty_pct` | float or null | % | trigger_now | Duty cycle of pwm |
| `channels[].rise_time_s` | float or null | s | trigger_now | Rise time of the edges |
| `channels[].fall_time_s` | float or null | s | trigger_now | Fall time of the edges |
| `channels[].load` | string or null |  | trigger_now | hiz or 50ohm (models with the load setting) |
| `channels[].gain` | string or null |  | trigger_now | x1 or x5 (models with the x5 gain) |
| `channels[].trigger` | string or null |  | trigger_now | internal, ext_pe, ext_ne |
| `channels[].burst_count` | uint or null |  | trigger_now | Periods in a burst; null: continuous |
| `channels[].burst_repetitions` | uint or null |  | trigger_now | Bursts; 65536: endless |
| `channels[].burst_period_s` | float or null | s | trigger_now | From the start of one burst to the next |
| `channels[].init_level_v` | float or null | V | trigger_now | The level before the signal starts |
| `channels[].last_level_v` | float or null | V | trigger_now | The level after the bursts |
| `channels[].hold_last` | bool or null |  | trigger_now | After the bursts the output holds the last sample of the waveform |
| `channels[].debounce_s` | float or null | s | trigger_now | The debouncer of the external trigger (both outputs) |
| `channels[].temp_protection` | bool or null |  | trigger_now | The output turns off when the DAC overheats (250-12) |
| `channels[].temp_alarm` | bool or null |  | trigger_now | The DAC has overheated since the alarm was reset (250-12; status only) |
| `channels[].axi` | bool or null |  | trigger_now | The waveform plays from the DMA memory (--axi) |
| `channels[].calibration` | bool or null |  | trigger_now | The calibration of the board was used |
| `channels[].set_by` | string or null |  | trigger_now | Who set it last: rp-generate and its pid |
| `channels[].set_at` | int or null |  | trigger_now | When it was set (unix time) |
| `trigger_out` | string or null |  | set | What DIO0_N gives: dac (the trigger of the generator), adc (of the acquisition), off (a GPIO) |
| `trigger_out` | string or null |  | status | What DIO0_N gives: dac (the trigger of the generator), adc (of the acquisition), off (a GPIO) |
