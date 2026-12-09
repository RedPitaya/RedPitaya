# led_control

The system LEDs of the board from the console: MMC (LED8, yellow, SD card activity), HB (LED9,
red, heartbeat) and ETH (the LEDs of the Ethernet connector). Every model has the same three; the
user LEDs LED0..LED7 are set with `dio`.

- The old form (`-y`, `-r`, `-e` with `=On`/`=Off`, `-z`, `-f`) works as before, by the old code:
  the OS, the web server and the production scripts use it. An argument that starts with `--`
  selects the named form, built on rp-cli (`--json`, `--describe`, exit codes).
- An LED that is off stays dark until it is turned on again or the board reboots.
- On a board with the E3 extension module connected, turning HB off reboots the board (the module
  resets it when the heartbeat stops): `--set HB=off` is refused there without `--force`.
- `--set` ends with E_BUSY while another owner's lease or the `dio` lock is held; reading is never
  stopped.

## Actions

| Action | What |
|---|---|
| `--get` (default) | Read the LEDs: on (showing their function) or off |
| `--set` | Turn LEDs on or off; the state after the change is returned |

## Options


**Other**

| Option | Value | What |
|---|---|---|
| `--force` | flag | Turn HB off also with the E3 extension module connected: the module then reboots the board (old -f) |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
led_control --json
```
Every LED: on or off

```
led_control --get HB
```
Is the heartbeat LED on

```
led_control --set MMC=off HB=off ETH=off
```
Every LED dark (as led_control -y=Off -r=Off -e=Off)

```
led_control --set ETH=on --json
```
The LEDs of the Ethernet connector on again

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_GENERIC | See the error message. |
| 2 | E_PARAM | Check the options: run the tool with --help or --describe. |
| 3 | E_RANGE | The value is out of range for this board model: see details.range. |
| 4 | E_BUSY | The device is used by another application or process: see details.owner. |
| 6 | E_HW | Hardware or driver error: see details.call. |
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `leds[].name` | string |  | get | MMC (LED8, yellow), HB (LED9, red) or ETH (the Ethernet connector) |
| `leds[].enabled` | bool |  | get | The LED shows its function (SD card activity, heartbeat, link and activity); false: it stays dark |
| `leds[].name` | string |  | set | MMC (LED8, yellow), HB (LED9, red) or ETH (the Ethernet connector) |
| `leds[].enabled` | bool |  | set | The LED shows its function (SD card activity, heartbeat, link and activity); false: it stays dark |
