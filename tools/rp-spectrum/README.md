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


## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Spectrum**

| Option | Value | What |
|---|---|---|
| `-m, --min` | float (Hz) 0..62500000, default 0 | The lowest frequency of the result and of the peak search |
| `-M, --max` | float (Hz) 0..62500000, default 62500000 | The highest frequency: it sets the decimation (16 periods of it in a capture); by default the highest of the model |
| `-W, --window` | rect\|hanning\|hamming\|blackman_harris\|flat_top\|kaiser_4\|kaiser_8, default hanning | The window function before the FFT |
| `-c, --count` | uint 1..1000, default 1 | Measurements one after the other, each with its peak |
| `-a, --average` | bool, default True | Every measurement averages 10 captures (in dB); --no-average or -n: one capture |
| `-n, --no_average` | flag | One capture per measurement (as --no-average) |

**Text**

| Option | Value | What |
|---|---|---|
| `-v, --values` | flag | Text: the peak of every input in every unit of rp-dsp (dBm, V, dBu, dBV, dBuV, mW, dBW) instead of dB |
| `-C, --csv` | flag | Text: the averaged spectrum as CSV, Frequency (Hz) and a column (dB) per input; one measurement |
| `-L, --csv_limit, --csv-limit` | flag | Text: the lowest and the highest level of every frequency over all captures as CSV; with --out CSV the file gets these columns too |

**Other**

| Option | Value | What |
|---|---|---|
| `--timeout` | duration (s), default 5 | How long to wait before giving up with E_TIMEOUT: 500ms, 10s, 2min |

**Output**

| Option | Value | What |
|---|---|---|
| `--out` | path | Write the data to this file on the board (whole or not at all), or send it to a host: tcp://HOST:PORT. Without it the result has only the summary |
| `--format` | csv\|bin\|bin_freq | Format of --out (csv, bin, bin_freq); by default from the extension, else csv |
| `--force` | flag | Replace a file that is there |
| `--sha256` | flag | Compute the SHA-256 of the data (files[].sha256; slower: 38 MB/s on the board) |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
rp-spectrum --json
```
The peak of every input over the whole band (10 captures averaged)

```
rp-spectrum -m 1k -M 100k -W flat_top --json
```
The peaks between 1 kHz and 100 kHz, flat top window (exact levels)

```
rp-spectrum -M 1M --count 5 --no-average --json
```
Five single captures up to 1 MHz, the peak of each

```
rp-spectrum -m 1 -M 20M -W flat_top --out /root/spectrum.csv --json
```
The spectrum up to 20 MHz as CSV: freq_hz, ch1_dbm, ...

```
rp-spectrum -M 100k -L -c 10 --out /root/limits.csv --json
```
The lowest and highest level of every frequency over 10 measurements

```
rp-spectrum -M 100k --out tcp://192.168.1.10:9000 --format bin --json
```
The spectrum (float32 dBm per input) sent to a host

```
rp-spectrum -M 1M --out /root/spectrum.bin --format bin_freq --json
```
BIN with the frequencies as channel 0: the file alone gives the spectrum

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
| `files[].path` | string |  |  | The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out |
| `files[].format` | string |  |  | bin (the BIN stream file of rpsa_client) or csv |
| `files[].size_bytes` | uint | B |  | Bytes written or sent |
| `files[].sha256` | string or null |  |  | SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256 |
| `spectrum.window` | string |  |  | The window function |
| `spectrum.min_hz` | float | Hz |  | The lowest frequency asked for |
| `spectrum.max_hz` | float | Hz |  | The highest frequency asked for |
| `spectrum.decimation` | uint |  |  | Decimation of the captures (from --max) |
| `spectrum.rate_hz` | float | Hz |  | Sample rate: ADC rate / decimation |
| `spectrum.resolution_hz` | float | Hz |  | The distance of two frequencies of the spectrum: rate / 16384 |
| `spectrum.first_hz` | float or null | Hz |  | The first frequency of the spectrum in the range; the file has the points from it in steps of resolution_hz; null without points |
| `spectrum.points` | uint |  |  | Frequencies of the spectrum between min_hz and max_hz (the rows of the file) |
| `spectrum.count` | uint |  |  | Measurements |
| `spectrum.averages` | uint |  |  | Captures per measurement (10 with averaging, else 1) |
| `channels[].channel` | uint |  |  | Input (1, 2, ...; ch1, ch2, ... in the text) |
| `channels[].peak_frequency_hz` | float | Hz |  | Frequency of the highest peak of all captures (the line 'peak summary') |
| `channels[].peak_dbm` | float | dBm |  | Level of that peak |
| `channels[].peak_v` | float | V |  | Amplitude of the peak of the last capture |
| `channels[].noise_floor_dbm` | float or null | dBm |  | The median level of the averaged spectrum in the range; null without points |
| `measurements[].index` | uint |  |  | 0, 1, ... |
| `measurements[].channels[].channel` | uint |  |  | Input |
| `measurements[].channels[].peak_frequency_hz` | float | Hz |  | Frequency of the peak of its last capture |
| `measurements[].channels[].peak_dbm` | float | dBm |  | Level of that peak |
