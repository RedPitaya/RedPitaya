# profiles

Shows the hardware profile of the board (model, ADC and DAC, inputs and outputs, the FPGA
configuration) from hw-profiles, and the values the user can override for this board model.
Built on rp-cli (`--json`, `--describe`, exit codes).

- The text output of `-f`, `-i`, `-n`, `-c`, `-v` and `-p` is read by the scripts of the OS
  (`overlay.sh` and others) and stays as it is; in the text mode a failing action keeps the old
  exit code of hw-profiles (2..6).
- With `--json` and no action it prints the whole profile as one JSON line.
- `-w KEY VALUE` and `-r KEY` change the user-defined values in `/etc/redpitaya` (needs root): the
  ADC and DAC rates, the analyzer rate, the low-pass filters, the generator speed limits.
- `--status` shows who holds the board: the loaded FPGA image, a web application, the SCPI and
  streaming servers, the lease and the locks of the console tools.
- `-pa` and `-t` (all board models) have no JSON form.

## Actions

| Action | What |
|---|---|
| `-p --print` (default) | Show the current profile |
| `--status` | Show who holds the board: the FPGA image, a web application, the SCPI and streaming servers, the lease, the locks of the tools |
| `-pa --print-all` | Show the profiles of all board models (no JSON form) |
| `-f --fpga` | Print the FPGA configuration name of the board (the directory of its bitstreams) |
| `-n --name` | Print the model name |
| `-i --id` | Print the model id |
| `-c --check` | Check the model in the EEPROM: 1 valid, 0 not |
| `-v --value` | Print one value of the profile |
| `-w --write` | Write a user-defined value for this board model (/etc/redpitaya, needs root) |
| `-r --remove` | Remove a user-defined value: the profile default applies again |
| `-t --table` | Print a table of the keys for all board models (no JSON form) |

## Options


Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
profiles --json
```
The whole profile of the board as one JSON line

```
profiles -v fast_adc_bits --json
```
One value of the profile: the bits of the fast ADC

```
profiles -f
```
The FPGA configuration name, as overlay.sh reads it

```
profiles -n
```
The model name

```
profiles --status --json
```
Who holds the board now, and can acquire or generate run

```
profiles -c --json
```
Is the model in the EEPROM a known one

```
profiles -w fast_adc_rate 122880000 --json
```
Override the ADC rate of this model (a board with another oscillator; needs root)

```
profiles -r fast_adc_rate --json
```
Back to the ADC rate of the profile (needs root)

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_GENERIC | See the error message. |
| 2 | E_PARAM | Check the options: run the tool with --help or --describe. |
| 3 | E_RANGE | The value is out of range for this board model: see details.range. |
| 6 | E_HW | Hardware or driver error: see details.call. |
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `board.model_id` | int |  | print | Model id (the enum of the hardware profiles) |
| `board.name` | string or null |  | print | Model name |
| `board.eeprom_model` | string or null |  | print | Model as written in the EEPROM |
| `board.eeprom_valid` | bool or null |  | print | The model in the EEPROM is a known one |
| `board.mac` | string or null |  | print | Ethernet MAC address from the EEPROM |
| `board.zynq` | string or null |  | print | Zynq device: Z7010 or Z7020 |
| `board.ram_mb` | uint or null | MB | print | DDR memory |
| `board.oscillator_hz` | uint or null | Hz | print | Oscillator frequency |
| `fpga.version` | string or null |  | print | FPGA configuration name (the directory of the bitstreams) |
| `fpga.dts_version` | string or null |  | print | Device tree name of the FPGA configuration |
| `fast_adc.channels` | uint or null |  | print | Fast ADC channels |
| `fast_adc.rate_hz` | uint or null | Hz | print | Fast ADC sample rate |
| `fast_adc.bits` | uint or null | bit | print | Fast ADC resolution |
| `fast_adc.signed` | bool or null |  | print | Fast ADC codes are signed |
| `fast_adc.full_scale_v` | float or null | V | print | Fast ADC full scale |
| `fast_adc.spectrum_rate_hz` | uint or null | Hz | print | Sample rate of the spectrum analyzer |
| `fast_adc.low_pass_hz` | uint or null | Hz | print | Fast ADC low-pass filter |
| `fast_adc.gain[].lv` | float or null |  | print | Input divider of the 1:1 (LV) mode, per channel |
| `fast_adc.gain[].hv` | float or null |  | print | Input divider of the 1:20 (HV) mode, per channel |
| `fast_adc.lv_hv` | bool or null |  | print | LV/HV input modes |
| `fast_adc.ac_dc` | bool or null |  | print | AC/DC input coupling |
| `fast_adc.filter` | bool or null |  | print | Equalization/shaping filter in the FPGA |
| `fast_adc.split_trigger` | bool or null |  | print | A trigger per channel |
| `fast_adc.mode_16bit` | bool or null |  | print | 16 bit mode |
| `fast_adc.calib_in_fpga` | bool or null |  | print | Calibration applied in the FPGA |
| `fast_dac.channels` | uint or null |  | print | Fast DAC channels |
| `fast_dac.rate_hz` | uint or null | Hz | print | Fast DAC sample rate |
| `fast_dac.bits` | uint or null | bit | print | Fast DAC resolution |
| `fast_dac.signed` | bool or null |  | print | Fast DAC codes are signed |
| `fast_dac.full_scale_v` | float or null | V | print | Fast DAC full scale |
| `fast_dac.out_full_scale_v[]` | float or null | V | print | Output full scale per channel, without the x5 gain |
| `fast_dac.low_pass_hz` | uint or null | Hz | print | Fast DAC low-pass filter |
| `fast_dac.gen_min_hz` | uint or null | Hz | print | Lowest generator frequency |
| `fast_dac.gen_max_hz` | uint or null | Hz | print | Highest generator frequency |
| `fast_dac.gain_x5` | bool or null |  | print | x1/x5 output gain |
| `fast_dac.load_50ohm` | bool or null |  | print | Hi-Z/50 Ohm load setting |
| `fast_dac.temp_protection` | bool or null |  | print | Output temperature protection |
| `slow_adc[].bits` | uint or null | bit | print | Slow ADC resolution per channel |
| `slow_adc[].signed` | bool or null |  | print | Slow ADC codes are signed |
| `slow_adc[].full_scale_v` | float or null | V | print | Slow ADC full scale |
| `slow_dac[].bits` | uint or null | bit | print | Slow DAC resolution per channel |
| `slow_dac[].signed` | bool or null |  | print | Slow DAC codes are signed |
| `slow_dac[].full_scale_v` | float or null | V | print | Slow DAC full scale |
| `ext_trigger.level_adjustable` | bool or null |  | print | External trigger level can be set |
| `ext_trigger.full_scale_v` | float or null | V | print | External trigger level full scale |
| `ext_trigger.signed` | bool or null |  | print | External trigger level is signed |
| `gpio.n` | uint or null |  | print | DIO_N lines |
| `gpio.p` | uint or null |  | print | DIO_P lines |
| `e3.present` | bool or null |  | print | E3 connector |
| `e3.high_speed_gpio` | bool or null |  | print | High-speed GPIO on E3 |
| `e3.high_speed_gpio_rate_hz` | uint or null | Hz | print | Rate of the high-speed GPIO |
| `e3.qspi_emmc` | bool or null |  | print | QSPI/eMMC on E3 |
| `features.daisy_clock_sync` | bool or null |  | print | Clock synchronization over the daisy chain (SATA) |
| `features.pll_control` | bool or null |  | print | PLL control |
| `features.attenuator_controller` | bool or null |  | print | Attenuator controller |
| `features.dma_v0_94` | bool or null |  | print | DMA in the v0.94 FPGA |
| `features.xstreaming` | bool or null |  | print | X-channel streaming |
| `features.fast_calibration` | bool or null |  | print | Calibration logic in the FPGA |
| `user_defined.fast_adc_rate.default_hz` | uint or null | Hz | print | Default of the profile |
| `user_defined.fast_adc_rate.overridden` | bool |  | print | Set by the user (/etc/redpitaya) |
| `user_defined.fast_adc_rate.value_hz` | uint or null | Hz | print | The value the board uses |
| `user_defined.fast_dac_rate.default_hz` | uint or null | Hz | print | Default of the profile |
| `user_defined.fast_dac_rate.overridden` | bool |  | print | Set by the user (/etc/redpitaya) |
| `user_defined.fast_dac_rate.value_hz` | uint or null | Hz | print | The value the board uses |
| `user_defined.spec_max_rate.default_hz` | uint or null | Hz | print | Default of the profile |
| `user_defined.spec_max_rate.overridden` | bool |  | print | Set by the user (/etc/redpitaya) |
| `user_defined.spec_max_rate.value_hz` | uint or null | Hz | print | The value the board uses |
| `user_defined.adc_low_pass.default_hz` | uint or null | Hz | print | Default of the profile |
| `user_defined.adc_low_pass.overridden` | bool |  | print | Set by the user (/etc/redpitaya) |
| `user_defined.adc_low_pass.value_hz` | uint or null | Hz | print | The value the board uses |
| `user_defined.dac_low_pass.default_hz` | uint or null | Hz | print | Default of the profile |
| `user_defined.dac_low_pass.overridden` | bool |  | print | Set by the user (/etc/redpitaya) |
| `user_defined.dac_low_pass.value_hz` | uint or null | Hz | print | The value the board uses |
| `user_defined.gen_min_speed.default_hz` | uint or null | Hz | print | Default of the profile |
| `user_defined.gen_min_speed.overridden` | bool |  | print | Set by the user (/etc/redpitaya) |
| `user_defined.gen_min_speed.value_hz` | uint or null | Hz | print | The value the board uses |
| `user_defined.gen_max_speed.default_hz` | uint or null | Hz | print | Default of the profile |
| `user_defined.gen_max_speed.overridden` | bool |  | print | Set by the user (/etc/redpitaya) |
| `user_defined.gen_max_speed.value_hz` | uint or null | Hz | print | The value the board uses |
| `fpga` | string |  | fpga | FPGA configuration name |
| `name` | string |  | name | Model name |
| `model_id` | int |  | id | Model id |
| `eeprom_valid` | bool |  | check | The model in the EEPROM is a known one |
| `key` | string |  | value | The key of -v |
| `value` | any |  | value | The value of the key (number or bool) |
| `fpga.image` | string or null |  | status | The loaded FPGA image (/tmp/loaded_fpga.inf); null: none |
| `fpga.base` | string or null |  | status | The image it is made from (v0.94 for v0.94_custom) |
| `fpga.md5` | string or null |  | status | md5 of the image of the last overlay.sh |
| `fpga.loaded_at` | string or null |  | status | When overlay.sh loaded it |
| `fpga.custom` | bool |  | status | A file of the user (overlay.sh NAME FILE) |
| `fpga.applied` | bool |  | status | The overlay is applied |
| `web_app.running` | bool |  | status | A web application runs (port 9002) |
| `web_app.id` | string or null |  | status | Its id (scopegenpro); null when not known |
| `web_app.title` | string or null |  | status | Its title |
| `web_app.since` | int or null |  | status | When it started (unix time) |
| `services.scpi` | bool |  | status | The SCPI server runs (port 5000) |
| `services.streaming` | bool |  | status | The streaming server runs (ports 18900-18903) |
| `lease.owner` | string or null |  | status | Who holds the lease of the board |
| `lease.client` | string or null |  | status | The MCP client of the owner |
| `lease.purpose` | string or null |  | status | What the board is leased for |
| `lease.since` | int or null |  | status | When it was taken (unix time) |
| `lease.until` | int or null |  | status | When it ends (unix time) |
| `lease.active` | bool or null |  | status | It has not ended |
| `lease.remaining_s` | int or null | s | status | Seconds left |
| `lease.yours` | bool |  | status | RP_LEASE_TOKEN is its token |
| `locks` | any |  | status | Subsystems other tools hold: [{subsystem, tool, pid, since, args, message}] |
| `free` | bool |  | status | Nothing stops a tool that needs the v0.94 image (acquire, generate) |
| `holders` | any |  | status | What stops it, the first one first: [{holder, message, remedy, ...}] as in E_BUSY |
| `key` | string |  | write | The user-defined key |
| `value_hz` | uint or null | Hz | write | The value the board uses now |
| `default_hz` | uint or null | Hz | write | Default of the profile |
| `overridden` | bool |  | write | Set by the user |
| `key` | string |  | remove | The user-defined key |
| `value_hz` | uint or null | Hz | remove | The value the board uses now |
| `default_hz` | uint or null | Hz | remove | Default of the profile |
| `overridden` | bool |  | remove | Set by the user |
