# lcr

LCR meter from the console: one measurement of the impedance of the device on the LCR extension
module at one frequency (|Z|, phase, series and parallel L, C, R, Q, D, X, G, B, |Y|). Built on
rp-cli (`--json`, `--describe`, exit codes) and librpapp_lcr.

- Needs the LCR extension module: its I2C expander (0x20 on /dev/i2c-0) selects the shunt.
  Without it the named form ends with E_HW (the old form prints "Extension module is not
  connected!" and exits 0).
- Output 1 drives a 0.5 V sine; both outputs are off after the measurement, also after Ctrl-C.
- `--shunt auto` (default) lets the meter change the shunt until it stays the same for 0.5 s,
  within `--timeout` (E_TIMEOUT); a fixed shunt measures after 0.5 s. The 1M position is
  1.3 MOhm on the module.
- The open/short correction files of the LCR web application are used when both exist.
- It takes the `fast_dac` and `fast_adc` locks and ends with E_BUSY while a web application, a
  server or another tool holds the board. Not supported (E_UNSUPPORTED) on models without
  outputs and on SIGNALlab 250-12 v1.0/v1.1.

## Positional form (unchanged)

```
lcr FREQ R_SHUNT [-v]      R_SHUNT 10|100|1000|10000|100000|1000000, 0 = automatic
lcr -s SHUNT_INDEX         select the shunt 0..5 on the module, nothing else
```

The old text output and exit codes stay as they were. Any argument that starts with `--` selects
the named form described below.
