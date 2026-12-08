# dio

The digital pins (DIO*_P, DIO*_N), the LEDs and the slow analog inputs and outputs (AIN, AOUT)
from the console: read, set, pulse, wait for a level, watch the changes. Built on rp-cli
(`--json`, `--describe`, exit codes) and librp.

- Names as in SCPI: `DIO0_P`, `DIO3_N`, `LED5` (any case), `AIN0`, `AOUT1`. DIO0_P is also the
  external trigger input of the acquisition.
- The pins keep their state after dio ends; `--reset` makes every digital pin an input and turns
  every LED off.
- `--pulse`, `--wait` and `--watch` time in software: about 0.1-1 ms.
- It takes the `dio` lock (`slow_analog` for `--ain`/`--aout`) and ends with E_BUSY while a web
  application, the SCPI server, the streaming server, the logic analyzer or another lease holds
  the board.

## Actions

| Action | What |
|---|---|
| `--get` (default) | Read the level and the direction of digital pins and LEDs |
| `--set` | Drive digital pins and LEDs |
| `--dir` | Set the direction of digital pins |
| `--reset` | Every digital pin an input, every LED off (rp_DpinReset) |
| `--pulse` | Pulse an output: --width at the --active level, --count times every --period; it ends at the idle level |
| `--wait` | Wait until a pin has the level (E_TIMEOUT after --timeout) |
| `--watch` | Record the changes of pins with their time for --duration |
| `--ain` | Read the slow analog inputs |
| `--aout` | Set the slow analog outputs, or read what they are set to |

## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Other**

| Option | Value | What |
|---|---|---|
| `--width` | duration (s) 1e-06..3600, default 0.01 | Length of a pulse |
| `--count` | uint 1..1000000, default 1 | Pulses |
| `--period` | duration (s) 2e-06..3600 | From the start of a pulse to the next (default twice --width) |
| `--active` | high\|low, default high | The level of a pulse; the pin idles at the other one |
| `--duration` | duration (s) 0.001..3600, default 1 | How long to watch |
| `--timeout` | duration (s), default 10 | How long to wait before giving up with E_TIMEOUT: 500ms, 10s, 2min |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
dio --json
```
Every digital pin and LED: level and direction

```
dio --set DIO0_N=1 LED1=1
```
Drive DIO0_N high and turn LED1 on

```
dio --pulse DIO2_N --width 5ms --count 3 --period 20ms
```
Three 5 ms pulses, 20 ms apart

```
dio --wait DIO0_P=1 --timeout 5s --json
```
Wait at most 5 s for DIO0_P to go high

```
dio --watch DIO0_P DIO1_P --duration 2s --json
```
The changes of two inputs over 2 s

```
dio --ain --json
```
The slow analog inputs

```
dio --aout AOUT0=0.5 AOUT1=1.2
```
Set two slow analog outputs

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
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `pins[].name` | string |  | get | DIO0_P .., DIO0_N .., LED0 .. |
| `pins[].direction` | string |  | get | in or out (a LED is always out) |
| `pins[].level` | uint |  | get | 0 or 1: the level on the pin (of an output: the one it drives) |
| `pins[].name` | string |  | set | DIO0_P .., DIO0_N .., LED0 .. |
| `pins[].direction` | string |  | set | in or out (a LED is always out) |
| `pins[].level` | uint |  | set | 0 or 1: the level on the pin (of an output: the one it drives) |
| `pins[].name` | string |  | dir | DIO0_P .., DIO0_N .., LED0 .. |
| `pins[].direction` | string |  | dir | in or out (a LED is always out) |
| `pins[].level` | uint |  | dir | 0 or 1: the level on the pin (of an output: the one it drives) |
| `pins[].name` | string |  | reset | DIO0_P .., DIO0_N .., LED0 .. |
| `pins[].direction` | string |  | reset | in or out (a LED is always out) |
| `pins[].level` | uint |  | reset | 0 or 1: the level on the pin (of an output: the one it drives) |
| `pin` | string |  | pulse | The pulsed pin |
| `active` | string |  | pulse | high or low |
| `count` | uint |  | pulse | Pulses given |
| `width_s` | float | s | pulse | Length of a pulse |
| `period_s` | float | s | pulse | Period of the pulses |
| `took_s` | float | s | pulse | From the first edge to the last |
| `pin` | string |  | wait | The pin |
| `level` | uint |  | wait | The level it reached |
| `waited_s` | float | s | wait | How long it took |
| `duration_s` | float | s | watch | How long the pins were watched |
| `polls` | uint |  | watch | Readings of the pins |
| `start[].name` | string |  | watch | A watched pin |
| `start[].level` | uint |  | watch | Its level at the start |
| `changes[].time_s` | float | s | watch | When it changed, from the start |
| `changes[].name` | string |  | watch | The pin |
| `changes[].level` | uint |  | watch | Its new level |
| `truncated` | bool |  | watch | More than 10000 changes: the rest is left out |
| `inputs[].name` | string |  | ain | AIN0 .. |
| `inputs[].value_v` | float | V | ain | Voltage |
| `inputs[].raw` | uint |  | ain | Converter code |
| `outputs[].name` | string |  | aout | AOUT0 .. |
| `outputs[].value_v` | float | V | aout | Voltage it is set to |
| `outputs[].raw` | uint |  | aout | Converter code |
| `outputs[].min_v` | float | V | aout | Lowest voltage of the output |
| `outputs[].max_v` | float | V | aout | Highest voltage of the output |
