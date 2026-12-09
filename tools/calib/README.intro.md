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
