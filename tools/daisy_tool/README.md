# daisy_tool

The daisy chain (SATA) connectors and the trigger output from the console: trigger sync, clock
sync, DIO0_N as a trigger output of the acquisition or of the generator, and the debouncers of
the external trigger.

- The old form (`-e`, `-c`, `-o`, `-t`, `-a`, `-g`, `-d`) works as before, by the old code. An
  argument that starts with `--` selects the named form, built on rp-cli (`--json`, `--describe`,
  exit codes) and librp.
- The settings are FPGA registers: they stay after the tool ends and are not reset by it.
- Clock sync exists only on models with a daisy chain clock (E_UNSUPPORTED on the others);
  `--dac-debounce` and `--trigger-out dac` need a model with a DAC.
- The named form needs the v0.94 image, ends with E_BUSY while a web application, the SCPI or
  streaming server or another lease holds the board, and takes the `fast_adc`/`fast_dac` locks of
  what it changes.
- `--json` also gives the registers as the FPGA holds them (`registers.*`): the external trigger
  register (housekeeping 0x1000, reserved bits included), the two debouncers in clocks and the
  transmitter and receiver bits of the clock sync. They need a librp with
  `rp_GetDaisyChainTrigReg`, `rp_GetDaisyChainClockSyncTxRx`, `rp_AcqGetExtTriggerDebouncerRaw`
  and `rp_GenGetExtTriggerDebouncerRaw`.


## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Settings**

| Option | Value | What |
|---|---|---|
| `--trig_sync, --trig-sync` | on\|off | Share the external trigger over the daisy chain connectors (old -e) |
| `--clock_sync, --clock-sync` | on\|off | Clock over the daisy chain connectors, transmit and receive (old -c; models with daisy clock sync) |
| `--trigger_out, --trigger-out` | off\|adc\|dac | What DIO0_N gives out: the trigger of the acquisition (adc), of the generator (dac), or nothing (off) (old -o and -t) |
| `--adc_debounce, --adc-debounce` | duration (s) 0..0.0083886 | Debouncer of the external trigger of the acquisition, e.g. 2.2us (old -a, in us; a bare number is seconds here) |
| `--dac_debounce, --dac-debounce` | duration (s) 0..0.0083886 | Debouncer of the external trigger of the generator, e.g. 500us (old -g; models with a DAC) |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
daisy_tool --json
```
The settings of the daisy chain and the trigger output

```
daisy_tool --trig-sync on --trigger-out adc --adc-debounce 2.2us
```
As daisy_tool -e=On -o=On -t=ADC -a2.2

```
daisy_tool --trigger-out off --json
```
DIO0_N no longer gives out a trigger

```
daisy_tool --clock-sync on
```
The clock over the daisy chain (a model that has it, cables connected)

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
| `trig_sync` | bool |  |  | The external trigger is shared over the daisy chain |
| `clock_sync` | bool or null |  |  | The clock goes over the daisy chain; null on a model without it |
| `trigger_out` | string |  |  | What DIO0_N gives out: off, adc or dac |
| `trigger_out_source` | string or null |  |  | The source selected for DIO0_N (also while off): adc or dac; null if unknown |
| `adc_debounce_s` | float | s |  | Debouncer of the acquisition trigger |
| `dac_debounce_s` | float or null | s |  | Debouncer of the generator trigger; null without a DAC |
| `registers.ext_trigger` | uint |  |  | Housekeeping 0x1000 as read, reserved bits included: bit 0 trig sync, bit 1 DIO0_N trigger output, bit 2 source (1 = dac) |
| `registers.adc_debounce` | uint |  |  | Debouncer register of the acquisition as read (20 bit), ADC clocks |
| `registers.dac_debounce` | uint or null |  |  | Debouncer register of the generator as read (20 bit), DAC clocks; null without a DAC |
| `registers.clock_sync_tx` | bool or null |  |  | Daisy chain clock transmitter enable bit; null on a model without clock sync |
| `registers.clock_sync_rx` | bool or null |  |  | Daisy chain clock receiver enable bit; null on a model without clock sync |
| `changed[]` | string |  |  | The options this call set, in the order they were applied |
