# bode

Bode analyzer from the console: output 1 drives a sine, IN1 measures the stimulus and IN2 the
response; for each frequency of a sweep it prints the gain (dB) and the phase (deg) of IN2
against IN1. Built on rp-cli (`--json`, `--describe`, exit codes) and librpapp (bodeApp).

- Wiring: OUT1 -> device under test -> IN2, and OUT1 -> IN1 (a T or a second cable). For the
  calibration (`--calibrate`, old `-calib`) connect OUT1 to both inputs directly.
- The sweep runs from the start to the stop frequency in `--steps` points, logarithmic or linear,
  with the arithmetic of the old tool. Each point measures 8 periods; `--averaging` measurements
  are averaged (the gain in dB, the phase of the last one, as before).
- The calibration file (`/tmp/ba_calib.data`, as the web Bode analyzer) is used when it exists;
  `--calibrate` writes it only after a whole sweep.
- `--out FILE` writes the points as CSV (frequency_hz, gain_db, phase_deg).
- It takes the `fast_dac` and `fast_adc` locks and ends with E_BUSY while a web application, a
  server or another tool holds the board. Ctrl-C (SIGINT/SIGTERM) stops before the next point,
  with the output off.

## Positional form (unchanged)

```
bode CHANNEL AMPLITUDE DC_BIAS AVERAGING STEPS START_FREQ STOP_FREQ SCALE PROBE
bode -calib
```

Every argument is required, SCALE is 0 (linear) or 1 (log). As before the output is always OUT1
(the channel argument is checked but not used), the text goes to the console, the exit code is 1
after a sweep and 255 after an error of the arguments. Any argument that starts with `--` selects
the named form described below.
