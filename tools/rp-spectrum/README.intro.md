# rp-spectrum

The spectrum of the fast ADC inputs (FFT of rp-dsp): the peak of every input, the averaged
spectrum as text CSV or into a file. Built on rp-cli and librp through `../rp-scope-common`; needs
the image v0.94. The old `spectrum` (used by the factory scripts) is a separate tool and stays as
it was.

- The measurement is that of `spectrum`: the same decimation (16 periods of `--max` in a capture),
  window, FFT and peaks. The text has its lines, with the inputs numbered from 1 (`ch1`, `ch2`, ...)
  as in JSON and files; `-L` prints the minimum and the maximum (the old tool the minimum twice).
- It never resets the board (as `spectrum -t`); the bypass filter is set on every input.
- `--max` is limited by the spectrum range of the model (board profile); `--count` is 1..1000; the
  averaged spectrum is the mean (in dB) over all captures.
- Every capture waits at most its length plus `--timeout`.
- `--out` (file or `tcp://`) takes the in-range points of the averaged spectrum:
  - `csv`: `freq_hz,ch1_dbm` per input, with `-L` also `chN_min_dbm,chN_max_dbm`;
  - `bin`: float32 dBm, a channel per input (id 1, 2, ...); the frequency of point i is
    `first_hz + i * resolution_hz` of the result;
  - `bin_freq`: the same with a channel id 0 first, the frequency of every point in Hz (float32):
    the file alone gives the spectrum. Its extension is `.bin` too, so give `--format bin_freq`.
- It takes the `fast_adc` lock; E_BUSY while another program holds the board.
