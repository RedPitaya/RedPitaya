# calib

The calibration of the board in the EEPROM: read it, write it, restore it from the factory zone,
reset it to the defaults. The old single-dash forms (`-r`, `-rv`, `-u`, `-fu`, `-wnm`, `-in`, ...)
work exactly as before and are what the factory scripts use. The new double-dash forms are built
on rp-cli (`--json`, `--describe`, exit codes).

- `calib --json` reports the user zone (`--factory`: the factory zone): the layout format and
  version, every parameter with its name, and the gain/offset of every channel set with the
  factory and default values next to it.
- `source` says where the values come from, found by comparing the zones with each other and with
  the defaults of the model: `factory` (equal to the factory zone), `user` (differs from both),
  `default` (equal to the defaults) or `mixed` (some sets factory, some default). A gain counts as
  equal within 1e-5; offsets and filters must be equal exactly.
- `in_use` says whether librp loads the zone as it is; when it does not, librp works with the
  defaults.
- `--write`, `--restore`, `--factory-reset`, `--defaults` and `--to-old` change the EEPROM. They
  need `--yes` and run the old form of the same action (shown in `ran`); without `--yes` they end
  with E_PARAM and name the old form.
- `--backup --out FILE` saves a zone in the file format of the old `-rb` (MD5, model, MAC, time,
  the raw zone; written whole or not at all, `--force` to replace, `--sha256`); `--restore` and the
  old `-wb` write it back. `--backup-info FILE` checks a backup (as the old `-s FILE`) and tells
  whether it is of this model and this board; it does not read the EEPROM.
- When the old code of a destructive action fails, the new form ends with E_HW and
  `details.old_exit_code`.
- Reading the EEPROM needs root.

## Actions

| Action | What |
|---|---|
| `--read -r -u` (default) | Show the calibration of the user zone (--factory: of the factory zone), both zones and the source of every set |
| `--backup` | Save the user zone (--factory: the factory zone) to the file --out, as the old -rb: MD5, model, MAC, time and the raw zone; restore writes it back |
| `--backup-info` | Show the header of a backup file and check its MD5, as the old -s FILE; does not read the EEPROM |
| `--write` | Write calibration values read from stdin, as the old -w: VALUE... in the old layout, ID VALUE... with --new_format |
| `--restore` | Write a backup made by --backup or the old -rb (stdin) after checking its model, MAC and MD5, as the old -wb |
| `--factory-reset` | Copy the factory zone into the user zone, as the old -d (--new_format: convert to the universal layout, -dn) |
| `--defaults` | Write the defaults of the model (no calibration), as the old -i |
| `--to-old` | Convert the user zone to the old layout of the model (ecosystems 0.98..1.04), as the old -o |

## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Output**

| Option | Value | What |
|---|---|---|
| `--out` | path | Write the data to this file on the board (whole or not at all), or send it to a host: tcp://HOST:PORT. Without it the result has only the summary |
| `--format` | bin | Format of --out (bin); by default from the extension, else bin |
| `--force` | flag | Replace a file that is there |
| `--sha256` | flag | Compute the SHA-256 of the data (files[].sha256; slower: 38 MB/s on the board) |

**Other**

| Option | Value | What |
|---|---|---|
| `-f, --factory` | flag | The factory zone instead of the user zone (old -f) |
| `--new_format, --new-format` | flag | The universal layout (old -n) |
| `--modify` | flag | Change only the parameters given as ID VALUE and keep the others (old -m) |
| `--filter_zero, --filter-zero` | flag | Defaults with the ADC filter of the FPGA disabled (old -e) |
| `--format_version, --format-version` | uint 5..6, default 6 | Universal layout of the defaults: 5 calibration in the API, 6 in the FPGA (old -5, -6) |
| `--yes` | flag | Confirm a destructive action: without it write, restore, factory_reset, defaults and to_old end with E_PARAM |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
calib --json
```
The calibration of the user zone, both zones and the source of every set

```
calib --factory --json
```
The calibration of the factory zone

```
calib --backup --out /root/calib_backup.bin --json
```
Save the user zone to a file (as calib -rb > FILE)

```
calib --backup-info /root/calib_backup.bin --json
```
Check a backup file (as calib -s FILE)

```
calib -r
```
The old form: the stored values in one line, as the factory scripts read them

```
calib --defaults --yes --new_format --json
```
Reset the user zone to the defaults of the model (as calib -in)

```
calib --factory-reset --yes --json
```
Copy the factory zone into the user zone (as calib -d)

```
calib --write --yes --new_format --modify --json
```
Change some universal parameters, ID VALUE pairs from stdin (as calib -wnm)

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
| `files[].path` | string |  | backup | The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out |
| `files[].format` | string |  | backup | bin (the BIN stream file of rpsa_client) or csv |
| `files[].size_bytes` | uint | B | backup | Bytes written or sent |
| `files[].sha256` | string or null |  | backup | SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256 |
| `model` | string |  | read | Board model (hw-profiles) |
| `zone` | string |  | read | The zone of the EEPROM the sets[] come from: user (what librp loads) or factory |
| `source` | string |  | read | Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default (the defaults of the model: no calibration), mixed (some sets factory, some default) |
| `in_use` | bool |  | read | librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then applies the defaults) |
| `same_as_factory` | bool or null |  | read | The user zone holds the same bytes as the factory zone; null when one can not be read |
| `zones[].name` | string |  | read | user or factory |
| `zones[].readable` | bool |  | read | The zone could be read |
| `zones[].format_id` | int or null |  | read | Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal |
| `zones[].format` | string or null |  | read | Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown |
| `zones[].write_count` | uint or null |  | read | The counter of writes (wpCheck), 0..255 |
| `zones[].size_bytes` | uint or null | B | read | Bytes of calibration data in the zone |
| `zones[].timestamp` | string or null |  | read | When it was written (universal layouts), UTC ISO 8601 |
| `zones[].commit` | string or null |  | read | Commit of the software that wrote it (universal layouts), hex |
| `zones[].broken` | bool |  | read | The data is not a valid calibration (unknown layout, missing parameters) |
| `zones[].source` | string or null |  | read | Source of the zone as "source" above; null when it can not be read |
| `zones[].params[].id` | int or null |  | read | Id of a universal parameter; null in the old layouts |
| `zones[].params[].name` | string |  | read | Name of the stored parameter |
| `zones[].params[].value` | int |  | read | Stored value (raw, as calib -rv prints it) |
| `sets[].set` | string |  | read | adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain) |
| `sets[].channel` | uint |  | read | Channel, from 1 |
| `sets[].gain` | float |  | read | Gain correction (1.0: none) |
| `sets[].offset` | int |  | read | Offset correction in ADC or DAC codes |
| `sets[].base_scale_v` | float | V | read | Base of the stored gain value |
| `sets[].calib_value` | uint |  | read | Stored gain value (gain * base) |
| `sets[].filter_aa` | uint or null |  | read | Coefficient AA of the equalization filter in the FPGA; null: no filter |
| `sets[].filter_bb` | uint or null |  | read | Coefficient BB of the filter |
| `sets[].filter_pp` | uint or null |  | read | Coefficient PP of the filter |
| `sets[].filter_kk` | uint or null |  | read | Coefficient KK of the filter |
| `sets[].source` | string |  | read | factory, user or default (see "source") |
| `sets[].factory_gain` | float or null |  | read | Gain in the factory zone; null when it has none |
| `sets[].factory_offset` | int or null |  | read | Offset in the factory zone |
| `sets[].default_gain` | float |  | read | Default gain of the model |
| `sets[].default_offset` | int |  | read | Default offset of the model |
| `model` | string |  | backup | Board model (hw-profiles) |
| `zone` | string |  | backup | The zone of the EEPROM the sets[] come from: user (what librp loads) or factory |
| `source` | string |  | backup | Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default (the defaults of the model: no calibration), mixed (some sets factory, some default) |
| `in_use` | bool |  | backup | librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then applies the defaults) |
| `same_as_factory` | bool or null |  | backup | The user zone holds the same bytes as the factory zone; null when one can not be read |
| `zones[].name` | string |  | backup | user or factory |
| `zones[].readable` | bool |  | backup | The zone could be read |
| `zones[].format_id` | int or null |  | backup | Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal |
| `zones[].format` | string or null |  | backup | Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown |
| `zones[].write_count` | uint or null |  | backup | The counter of writes (wpCheck), 0..255 |
| `zones[].size_bytes` | uint or null | B | backup | Bytes of calibration data in the zone |
| `zones[].timestamp` | string or null |  | backup | When it was written (universal layouts), UTC ISO 8601 |
| `zones[].commit` | string or null |  | backup | Commit of the software that wrote it (universal layouts), hex |
| `zones[].broken` | bool |  | backup | The data is not a valid calibration (unknown layout, missing parameters) |
| `zones[].source` | string or null |  | backup | Source of the zone as "source" above; null when it can not be read |
| `zones[].params[].id` | int or null |  | backup | Id of a universal parameter; null in the old layouts |
| `zones[].params[].name` | string |  | backup | Name of the stored parameter |
| `zones[].params[].value` | int |  | backup | Stored value (raw, as calib -rv prints it) |
| `sets[].set` | string |  | backup | adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain) |
| `sets[].channel` | uint |  | backup | Channel, from 1 |
| `sets[].gain` | float |  | backup | Gain correction (1.0: none) |
| `sets[].offset` | int |  | backup | Offset correction in ADC or DAC codes |
| `sets[].base_scale_v` | float | V | backup | Base of the stored gain value |
| `sets[].calib_value` | uint |  | backup | Stored gain value (gain * base) |
| `sets[].filter_aa` | uint or null |  | backup | Coefficient AA of the equalization filter in the FPGA; null: no filter |
| `sets[].filter_bb` | uint or null |  | backup | Coefficient BB of the filter |
| `sets[].filter_pp` | uint or null |  | backup | Coefficient PP of the filter |
| `sets[].filter_kk` | uint or null |  | backup | Coefficient KK of the filter |
| `sets[].source` | string |  | backup | factory, user or default (see "source") |
| `sets[].factory_gain` | float or null |  | backup | Gain in the factory zone; null when it has none |
| `sets[].factory_offset` | int or null |  | backup | Offset in the factory zone |
| `sets[].default_gain` | float |  | backup | Default gain of the model |
| `sets[].default_offset` | int |  | backup | Default offset of the model |
| `model` | string |  | write | Board model (hw-profiles) |
| `zone` | string |  | write | The zone of the EEPROM the sets[] come from: user (what librp loads) or factory |
| `source` | string |  | write | Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default (the defaults of the model: no calibration), mixed (some sets factory, some default) |
| `in_use` | bool |  | write | librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then applies the defaults) |
| `same_as_factory` | bool or null |  | write | The user zone holds the same bytes as the factory zone; null when one can not be read |
| `zones[].name` | string |  | write | user or factory |
| `zones[].readable` | bool |  | write | The zone could be read |
| `zones[].format_id` | int or null |  | write | Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal |
| `zones[].format` | string or null |  | write | Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown |
| `zones[].write_count` | uint or null |  | write | The counter of writes (wpCheck), 0..255 |
| `zones[].size_bytes` | uint or null | B | write | Bytes of calibration data in the zone |
| `zones[].timestamp` | string or null |  | write | When it was written (universal layouts), UTC ISO 8601 |
| `zones[].commit` | string or null |  | write | Commit of the software that wrote it (universal layouts), hex |
| `zones[].broken` | bool |  | write | The data is not a valid calibration (unknown layout, missing parameters) |
| `zones[].source` | string or null |  | write | Source of the zone as "source" above; null when it can not be read |
| `zones[].params[].id` | int or null |  | write | Id of a universal parameter; null in the old layouts |
| `zones[].params[].name` | string |  | write | Name of the stored parameter |
| `zones[].params[].value` | int |  | write | Stored value (raw, as calib -rv prints it) |
| `sets[].set` | string |  | write | adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain) |
| `sets[].channel` | uint |  | write | Channel, from 1 |
| `sets[].gain` | float |  | write | Gain correction (1.0: none) |
| `sets[].offset` | int |  | write | Offset correction in ADC or DAC codes |
| `sets[].base_scale_v` | float | V | write | Base of the stored gain value |
| `sets[].calib_value` | uint |  | write | Stored gain value (gain * base) |
| `sets[].filter_aa` | uint or null |  | write | Coefficient AA of the equalization filter in the FPGA; null: no filter |
| `sets[].filter_bb` | uint or null |  | write | Coefficient BB of the filter |
| `sets[].filter_pp` | uint or null |  | write | Coefficient PP of the filter |
| `sets[].filter_kk` | uint or null |  | write | Coefficient KK of the filter |
| `sets[].source` | string |  | write | factory, user or default (see "source") |
| `sets[].factory_gain` | float or null |  | write | Gain in the factory zone; null when it has none |
| `sets[].factory_offset` | int or null |  | write | Offset in the factory zone |
| `sets[].default_gain` | float |  | write | Default gain of the model |
| `sets[].default_offset` | int |  | write | Default offset of the model |
| `model` | string |  | restore | Board model (hw-profiles) |
| `zone` | string |  | restore | The zone of the EEPROM the sets[] come from: user (what librp loads) or factory |
| `source` | string |  | restore | Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default (the defaults of the model: no calibration), mixed (some sets factory, some default) |
| `in_use` | bool |  | restore | librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then applies the defaults) |
| `same_as_factory` | bool or null |  | restore | The user zone holds the same bytes as the factory zone; null when one can not be read |
| `zones[].name` | string |  | restore | user or factory |
| `zones[].readable` | bool |  | restore | The zone could be read |
| `zones[].format_id` | int or null |  | restore | Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal |
| `zones[].format` | string or null |  | restore | Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown |
| `zones[].write_count` | uint or null |  | restore | The counter of writes (wpCheck), 0..255 |
| `zones[].size_bytes` | uint or null | B | restore | Bytes of calibration data in the zone |
| `zones[].timestamp` | string or null |  | restore | When it was written (universal layouts), UTC ISO 8601 |
| `zones[].commit` | string or null |  | restore | Commit of the software that wrote it (universal layouts), hex |
| `zones[].broken` | bool |  | restore | The data is not a valid calibration (unknown layout, missing parameters) |
| `zones[].source` | string or null |  | restore | Source of the zone as "source" above; null when it can not be read |
| `zones[].params[].id` | int or null |  | restore | Id of a universal parameter; null in the old layouts |
| `zones[].params[].name` | string |  | restore | Name of the stored parameter |
| `zones[].params[].value` | int |  | restore | Stored value (raw, as calib -rv prints it) |
| `sets[].set` | string |  | restore | adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain) |
| `sets[].channel` | uint |  | restore | Channel, from 1 |
| `sets[].gain` | float |  | restore | Gain correction (1.0: none) |
| `sets[].offset` | int |  | restore | Offset correction in ADC or DAC codes |
| `sets[].base_scale_v` | float | V | restore | Base of the stored gain value |
| `sets[].calib_value` | uint |  | restore | Stored gain value (gain * base) |
| `sets[].filter_aa` | uint or null |  | restore | Coefficient AA of the equalization filter in the FPGA; null: no filter |
| `sets[].filter_bb` | uint or null |  | restore | Coefficient BB of the filter |
| `sets[].filter_pp` | uint or null |  | restore | Coefficient PP of the filter |
| `sets[].filter_kk` | uint or null |  | restore | Coefficient KK of the filter |
| `sets[].source` | string |  | restore | factory, user or default (see "source") |
| `sets[].factory_gain` | float or null |  | restore | Gain in the factory zone; null when it has none |
| `sets[].factory_offset` | int or null |  | restore | Offset in the factory zone |
| `sets[].default_gain` | float |  | restore | Default gain of the model |
| `sets[].default_offset` | int |  | restore | Default offset of the model |
| `model` | string |  | factory_reset | Board model (hw-profiles) |
| `zone` | string |  | factory_reset | The zone of the EEPROM the sets[] come from: user (what librp loads) or factory |
| `source` | string |  | factory_reset | Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default (the defaults of the model: no calibration), mixed (some sets factory, some default) |
| `in_use` | bool |  | factory_reset | librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then applies the defaults) |
| `same_as_factory` | bool or null |  | factory_reset | The user zone holds the same bytes as the factory zone; null when one can not be read |
| `zones[].name` | string |  | factory_reset | user or factory |
| `zones[].readable` | bool |  | factory_reset | The zone could be read |
| `zones[].format_id` | int or null |  | factory_reset | Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal |
| `zones[].format` | string or null |  | factory_reset | Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown |
| `zones[].write_count` | uint or null |  | factory_reset | The counter of writes (wpCheck), 0..255 |
| `zones[].size_bytes` | uint or null | B | factory_reset | Bytes of calibration data in the zone |
| `zones[].timestamp` | string or null |  | factory_reset | When it was written (universal layouts), UTC ISO 8601 |
| `zones[].commit` | string or null |  | factory_reset | Commit of the software that wrote it (universal layouts), hex |
| `zones[].broken` | bool |  | factory_reset | The data is not a valid calibration (unknown layout, missing parameters) |
| `zones[].source` | string or null |  | factory_reset | Source of the zone as "source" above; null when it can not be read |
| `zones[].params[].id` | int or null |  | factory_reset | Id of a universal parameter; null in the old layouts |
| `zones[].params[].name` | string |  | factory_reset | Name of the stored parameter |
| `zones[].params[].value` | int |  | factory_reset | Stored value (raw, as calib -rv prints it) |
| `sets[].set` | string |  | factory_reset | adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain) |
| `sets[].channel` | uint |  | factory_reset | Channel, from 1 |
| `sets[].gain` | float |  | factory_reset | Gain correction (1.0: none) |
| `sets[].offset` | int |  | factory_reset | Offset correction in ADC or DAC codes |
| `sets[].base_scale_v` | float | V | factory_reset | Base of the stored gain value |
| `sets[].calib_value` | uint |  | factory_reset | Stored gain value (gain * base) |
| `sets[].filter_aa` | uint or null |  | factory_reset | Coefficient AA of the equalization filter in the FPGA; null: no filter |
| `sets[].filter_bb` | uint or null |  | factory_reset | Coefficient BB of the filter |
| `sets[].filter_pp` | uint or null |  | factory_reset | Coefficient PP of the filter |
| `sets[].filter_kk` | uint or null |  | factory_reset | Coefficient KK of the filter |
| `sets[].source` | string |  | factory_reset | factory, user or default (see "source") |
| `sets[].factory_gain` | float or null |  | factory_reset | Gain in the factory zone; null when it has none |
| `sets[].factory_offset` | int or null |  | factory_reset | Offset in the factory zone |
| `sets[].default_gain` | float |  | factory_reset | Default gain of the model |
| `sets[].default_offset` | int |  | factory_reset | Default offset of the model |
| `model` | string |  | defaults | Board model (hw-profiles) |
| `zone` | string |  | defaults | The zone of the EEPROM the sets[] come from: user (what librp loads) or factory |
| `source` | string |  | defaults | Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default (the defaults of the model: no calibration), mixed (some sets factory, some default) |
| `in_use` | bool |  | defaults | librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then applies the defaults) |
| `same_as_factory` | bool or null |  | defaults | The user zone holds the same bytes as the factory zone; null when one can not be read |
| `zones[].name` | string |  | defaults | user or factory |
| `zones[].readable` | bool |  | defaults | The zone could be read |
| `zones[].format_id` | int or null |  | defaults | Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal |
| `zones[].format` | string or null |  | defaults | Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown |
| `zones[].write_count` | uint or null |  | defaults | The counter of writes (wpCheck), 0..255 |
| `zones[].size_bytes` | uint or null | B | defaults | Bytes of calibration data in the zone |
| `zones[].timestamp` | string or null |  | defaults | When it was written (universal layouts), UTC ISO 8601 |
| `zones[].commit` | string or null |  | defaults | Commit of the software that wrote it (universal layouts), hex |
| `zones[].broken` | bool |  | defaults | The data is not a valid calibration (unknown layout, missing parameters) |
| `zones[].source` | string or null |  | defaults | Source of the zone as "source" above; null when it can not be read |
| `zones[].params[].id` | int or null |  | defaults | Id of a universal parameter; null in the old layouts |
| `zones[].params[].name` | string |  | defaults | Name of the stored parameter |
| `zones[].params[].value` | int |  | defaults | Stored value (raw, as calib -rv prints it) |
| `sets[].set` | string |  | defaults | adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain) |
| `sets[].channel` | uint |  | defaults | Channel, from 1 |
| `sets[].gain` | float |  | defaults | Gain correction (1.0: none) |
| `sets[].offset` | int |  | defaults | Offset correction in ADC or DAC codes |
| `sets[].base_scale_v` | float | V | defaults | Base of the stored gain value |
| `sets[].calib_value` | uint |  | defaults | Stored gain value (gain * base) |
| `sets[].filter_aa` | uint or null |  | defaults | Coefficient AA of the equalization filter in the FPGA; null: no filter |
| `sets[].filter_bb` | uint or null |  | defaults | Coefficient BB of the filter |
| `sets[].filter_pp` | uint or null |  | defaults | Coefficient PP of the filter |
| `sets[].filter_kk` | uint or null |  | defaults | Coefficient KK of the filter |
| `sets[].source` | string |  | defaults | factory, user or default (see "source") |
| `sets[].factory_gain` | float or null |  | defaults | Gain in the factory zone; null when it has none |
| `sets[].factory_offset` | int or null |  | defaults | Offset in the factory zone |
| `sets[].default_gain` | float |  | defaults | Default gain of the model |
| `sets[].default_offset` | int |  | defaults | Default offset of the model |
| `model` | string |  | to_old | Board model (hw-profiles) |
| `zone` | string |  | to_old | The zone of the EEPROM the sets[] come from: user (what librp loads) or factory |
| `source` | string |  | to_old | Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default (the defaults of the model: no calibration), mixed (some sets factory, some default) |
| `in_use` | bool |  | to_old | librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then applies the defaults) |
| `same_as_factory` | bool or null |  | to_old | The user zone holds the same bytes as the factory zone; null when one can not be read |
| `zones[].name` | string |  | to_old | user or factory |
| `zones[].readable` | bool |  | to_old | The zone could be read |
| `zones[].format_id` | int or null |  | to_old | Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal |
| `zones[].format` | string or null |  | to_old | Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown |
| `zones[].write_count` | uint or null |  | to_old | The counter of writes (wpCheck), 0..255 |
| `zones[].size_bytes` | uint or null | B | to_old | Bytes of calibration data in the zone |
| `zones[].timestamp` | string or null |  | to_old | When it was written (universal layouts), UTC ISO 8601 |
| `zones[].commit` | string or null |  | to_old | Commit of the software that wrote it (universal layouts), hex |
| `zones[].broken` | bool |  | to_old | The data is not a valid calibration (unknown layout, missing parameters) |
| `zones[].source` | string or null |  | to_old | Source of the zone as "source" above; null when it can not be read |
| `zones[].params[].id` | int or null |  | to_old | Id of a universal parameter; null in the old layouts |
| `zones[].params[].name` | string |  | to_old | Name of the stored parameter |
| `zones[].params[].value` | int |  | to_old | Stored value (raw, as calib -rv prints it) |
| `sets[].set` | string |  | to_old | adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain) |
| `sets[].channel` | uint |  | to_old | Channel, from 1 |
| `sets[].gain` | float |  | to_old | Gain correction (1.0: none) |
| `sets[].offset` | int |  | to_old | Offset correction in ADC or DAC codes |
| `sets[].base_scale_v` | float | V | to_old | Base of the stored gain value |
| `sets[].calib_value` | uint |  | to_old | Stored gain value (gain * base) |
| `sets[].filter_aa` | uint or null |  | to_old | Coefficient AA of the equalization filter in the FPGA; null: no filter |
| `sets[].filter_bb` | uint or null |  | to_old | Coefficient BB of the filter |
| `sets[].filter_pp` | uint or null |  | to_old | Coefficient PP of the filter |
| `sets[].filter_kk` | uint or null |  | to_old | Coefficient KK of the filter |
| `sets[].source` | string |  | to_old | factory, user or default (see "source") |
| `sets[].factory_gain` | float or null |  | to_old | Gain in the factory zone; null when it has none |
| `sets[].factory_offset` | int or null |  | to_old | Offset in the factory zone |
| `sets[].default_gain` | float |  | to_old | Default gain of the model |
| `sets[].default_offset` | int |  | to_old | Default offset of the model |
| `backup.md5` | string |  | backup | MD5 of the header and the data, hex, as stored in the file |
| `backup.hash_valid` | bool |  | backup | The stored MD5 matches the content |
| `backup.model_id` | int |  | backup | Model id of the board the backup was made on (rp_HPeModels_t) |
| `backup.model` | string |  | backup | Model name of that board |
| `backup.mac` | string |  | backup | MAC address of that board, XX:XX:XX:XX:XX:XX |
| `backup.created` | string |  | backup | When the backup was made, UTC ISO 8601 |
| `backup.calib_size_bytes` | uint | B | backup | Bytes of calibration data in the file |
| `backup.format_id` | int or null |  | backup | Layout of the calibration data (see zones[].format_id); null: unknown |
| `backup.format` | string or null |  | backup | Name of the layout; null: unknown |
| `backup.md5` | string |  | backup_info | MD5 of the header and the data, hex, as stored in the file |
| `backup.hash_valid` | bool |  | backup_info | The stored MD5 matches the content |
| `backup.model_id` | int |  | backup_info | Model id of the board the backup was made on (rp_HPeModels_t) |
| `backup.model` | string |  | backup_info | Model name of that board |
| `backup.mac` | string |  | backup_info | MAC address of that board, XX:XX:XX:XX:XX:XX |
| `backup.created` | string |  | backup_info | When the backup was made, UTC ISO 8601 |
| `backup.calib_size_bytes` | uint | B | backup_info | Bytes of calibration data in the file |
| `backup.format_id` | int or null |  | backup_info | Layout of the calibration data (see zones[].format_id); null: unknown |
| `backup.format` | string or null |  | backup_info | Name of the layout; null: unknown |
| `backup.file` | string |  | backup_info | The backup file |
| `backup.size_bytes` | uint | B | backup_info | Size of the file |
| `backup.matches_model` | bool or null |  | backup_info | The backup is of the model of this board (restore checks it) |
| `backup.matches_mac` | bool or null |  | backup_info | The backup is of this board: its MAC address (restore checks it); null: unknown |
| `ran` | string |  | write | The old form that was run, e.g. "calib -wnm" |
| `ran` | string |  | restore | The old form that was run, e.g. "calib -wnm" |
| `ran` | string |  | factory_reset | The old form that was run, e.g. "calib -wnm" |
| `ran` | string |  | defaults | The old form that was run, e.g. "calib -wnm" |
| `ran` | string |  | to_old | The old form that was run, e.g. "calib -wnm" |
