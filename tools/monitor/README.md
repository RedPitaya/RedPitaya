# monitor

`monitor` reads the analog monitoring of the Zynq (XADC: temperature, supply voltages), the slow
analog inputs and outputs, the identity of the board (FPGA configuration, device tree, model),
measures the FPGA clock, sets the slow DAC and reads and writes 32-bit FPGA registers through
`/dev/mem`.

## Two command lines

- **The old one** (no argument starting with `--`) runs the old code: `monitor ADDR`,
  `ADDR-COUNT`, `ADDR VALUE`, `ADDR w VALUE`, `-ams`, `-ams_graph`, `-sdac`, `-c`, `-f`, `-d`, `-n`,
  `-i`, `-ph`, `-posc`, `-pasg`, `-pasg_ch1`, `-pasg_ch2`, `-pams`, `-pdaisy`, `-r`. The factory test
  scripts and the OS scripts (`getsysinfo.sh`, `bug_report.sh`) parse its output: stdout, stderr and
  the exit codes of these forms stay byte for byte as they were. Three old defects are fixed: a
  command line that matches no form prints `Invalid arguments` and the usage to stderr, exit 1 (it
  mapped the page of address 0 and exited 0); `ADDR-COUNT` reads across a page (it wrapped to the
  start of the page); `-sdac` with a word that is not a number prints `Invalid voltage: WORD`, exit 1,
  and sets nothing (it set 0 V).
- **The new one** (rp-cli): any argument starting with `--` selects it. `--json`, `--describe`,
  `--help`, the long names of the actions, `--read ADDR [COUNT]` and `--write ADDR VALUE`. The old
  single-dash action names work there too (`monitor -ams --json`). Without `--json` an action prints
  what its old form prints.

`--write` is `destructive`: it writes any physical address without a check. `--read` and `--write`
take a 4-byte aligned address and stay inside one 4 KiB page. `--write` and `--sdac` stop with
`E_BUSY` under another owner's lease (`RP_LEASE_TOKEN` of the owner lets them through); the FPGA image,
the web application and SCPI are not checked and no lock is taken. The old forms are not checked.

## Actions

| Action | What |
|---|---|
| `-ams --ams` (default) | Read the analog mixed signals: the Zynq temperature, the slow analog inputs, the supply voltages (XADC), the slow analog outputs |
| `-ams_graph --ams-graph` | Show the AMS readings as live gauges until Ctrl+C (no JSON form) |
| `-sdac --sdac` | Set the slow analog outputs |
| `-c --clock` | Measure the clock of the FPGA (Hz) |
| `-f --fpga` | Print the FPGA configuration name of the model |
| `-d --dts` | Print the device tree name of the FPGA configuration |
| `-n --name` | Print the model name |
| `-i --id` | Print the model id |
| `--versions` | The versions of the ecosystem, the OS, the FPGA configuration and the model (JSON or text) |
| `-ph --print-house` | Print the registers of the housekeeping block (no JSON form) |
| `-posc --print-osc` | Print the registers of the oscilloscope (no JSON form) |
| `-pasg --print-asg` | Print the registers of the arbitrary signal generator (no JSON form) |
| `-pasg_ch1 --print-asg-ch1` | Print the signal buffer of generator channel 1 (no JSON form) |
| `-pasg_ch2 --print-asg-ch2` | Print the signal buffer of generator channel 2 (no JSON form) |
| `-pams --print-ams` | Print the registers of the analog mixed signals block (no JSON form) |
| `-pdaisy --print-daisy` | Print the registers of the daisy chain block (no JSON form) |
| `-r --reserved` | Show the memory reserved for DMA |
| `--read` | Read 32-bit registers (the old 'monitor ADDR' and 'monitor ADDR-COUNT') |
| `--write` | Write a 32-bit register (the old 'monitor ADDR VALUE'); any address of the physical memory, no check |

## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
monitor --json
```
The AMS readings (temperature, supplies, slow analog inputs and outputs) as JSON

```
monitor -ams
```
The same as the old table (the factory scripts read it)

```
monitor --clock --json
```
The FPGA clock as measured by the FPGA

```
monitor --versions --json
```
Ecosystem, OS, FPGA configuration and model

```
monitor --read 0x40000000 4 --json
```
Four registers of the housekeeping block from its id register on

```
monitor --sdac 0.5 1.2
```
AOUT0 to 0.5 V and AOUT1 to 1.2 V

```
monitor --write 0x40000030 0x0F
```
Turn LED0..LED3 on through the housekeeping register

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
| `channels[].id` | uint |  | ams | The #ID column of -ams |
| `channels[].name` | string |  | ams | temp, ai0..ai4, vccpint, vccpaux, vccbram, vccint, vccaux, vccddr, ao0..ao3 |
| `channels[].description` | string |  | ams | The Desc column of -ams: the name and the nominal value, e.g. VCCDDR(1V5) |
| `channels[].value` | float or null |  | ams | The reading in the unit of the channel; null if it could not be read |
| `channels[].unit` | string |  | ams | C for temp, V for the others |
| `channels[].raw` | uint or null |  | ams | The converter code; null if it could not be read |
| `channels[].ok` | bool |  | ams | The reading succeeded (the ERROR of -ams otherwise) |
| `frequency_hz` | uint | Hz | clock | The clock the FPGA counts (the frequency meter of the housekeeping block) |
| `start` | uint |  | reserved | First address of the memory reserved for DMA |
| `end` | uint |  | reserved | The address after the last one |
| `size_bytes` | uint | B | reserved | Its size |
| `fpga` | string |  | fpga | FPGA configuration name of the model (the directory of its bitstreams) |
| `dts` | string |  | dts | Device tree name of the FPGA configuration |
| `name` | string |  | name | Model name |
| `model_id` | int |  | id | Model id (the enum of the hardware profiles) |
| `tool` | string |  | versions | VERSION-REVISION of this build of monitor |
| `ecosystem` | string or null |  | versions | Version of the ecosystem (/opt/redpitaya/version.txt) |
| `ecosystem_build` | string or null |  | versions | Build of the ecosystem |
| `os` | string or null |  | versions | Version of the OS image (/root/.version) |
| `fpga` | string or null |  | versions | FPGA configuration name of the model |
| `dts` | string or null |  | versions | Device tree name of the FPGA configuration |
| `model_name` | string or null |  | versions | Model name |
| `model_id` | int or null |  | versions | Model id |
| `outputs[].name` | string |  | sdac | AOUT0 .. |
| `outputs[].value_v` | float | V | sdac | The voltage it was set to |
| `registers[].address` | uint |  | read | Physical address |
| `registers[].value` | uint |  | read | The 32-bit word read there |
| `address` | uint |  | write | Physical address |
| `value` | uint |  | write | The 32-bit word written there |
