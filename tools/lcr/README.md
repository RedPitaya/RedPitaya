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


## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Measurement**

| Option | Value | What |
|---|---|---|
| `--freq` | uint (Hz) 1..1000000 | Frequency of the measurement (whole Hz); needed unless --set-shunt |
| `--shunt` | auto\|10\|100\|1k\|10k\|100k\|1M, default auto | Shunt resistor of the module, Ohm; auto: the meter chooses it |

**Module**

| Option | Value | What |
|---|---|---|
| `--set_shunt, --set-shunt` | 10\|100\|1k\|10k\|100k\|1M | Only select the shunt relay of the module and end, no measurement (as the old lcr -s N) |

**Other**

| Option | Value | What |
|---|---|---|
| `--timeout` | duration (s), default 10 | How long to wait before giving up with E_TIMEOUT: 500ms, 10s, 2min |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
lcr --freq 1k --json
```
One measurement at 1 kHz, the shunt chosen by the meter

```
lcr --freq 100k --shunt 100 --json
```
At 100 kHz with the 100 Ohm shunt

```
lcr --set-shunt 1k --json
```
Only switch the module to the 1 kOhm shunt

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
| `frequency_hz` | uint or null | Hz |  | Frequency; null with --set-shunt |
| `shunt_ohm` | float | Ohm |  | Shunt in use (the 1M position is 1.3 MOhm) |
| `shunt_auto` | bool |  |  | The meter chose the shunt |
| `correction` | bool or null |  |  | The open/short correction files of the LCR application were there (both); null with --set-shunt |
| `z_ohm` | float or null | Ohm |  | \|Z\|; null if not a number |
| `phase_deg` | float or null | deg |  | Phase of Z; null if not a number |
| `ls_h` | float or null | H |  | Series inductance; null if not a number |
| `cs_f` | float or null | F |  | Series capacitance; null if not a number |
| `rs_ohm` | float or null | Ohm |  | Series resistance; null if not a number |
| `lp_h` | float or null | H |  | Parallel inductance; null if not a number |
| `cp_f` | float or null | F |  | Parallel capacitance; null if not a number |
| `rp_ohm` | float or null | Ohm |  | Parallel resistance; null if not a number |
| `q` | float or null |  |  | Quality factor; null if not a number |
| `d` | float or null |  |  | Dissipation factor; null if not a number |
| `xs_ohm` | float or null | Ohm |  | Series reactance (the old text calls it Xs [H]); null if not a number |
| `gp_siemens` | float or null | S |  | Parallel conductance; null if not a number |
| `bp_siemens` | float or null | S |  | Parallel susceptance; null if not a number |
| `y_abs_siemens` | float or null | S |  | \|Y\|; null if not a number |
| `phase_y_deg` | float or null | deg |  | Phase of Y (-phase of Z); null if not a number |
