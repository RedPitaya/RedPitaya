# rp-la

The logic analyzer from the console: 8 lines DIN0..DIN7 (DIO0_P..DIO7_P), a trigger, a summary of
every line, the capture as a file, the protocol decoders of librp-la (UART, SPI, I2C, CAN). Built
on rp-cli (`--json`, `--describe`, exit codes, `--out`) and librp-la; no web application needed.

- It needs the FPGA image `logic`. With another image E_BUSY says what to do; `--load-fpga` loads
  `logic` when nothing holds the board (no web application, SCPI or streaming server, lease, tool)
  and leaves it loaded; `--restore-fpga` loads v0.94 again for the other tools. librp-la and the
  devicetree of `logic` must be of the same build (the DMA through `/dev/rp_resmem`).
- The sample rate is the FPGA clock (125 MHz; 122.88 MHz on the SDRlab, 250 MHz on the 250-12)
  divided by a whole decimation 1..1024; `--rate` takes the nearest one (a warning when it differs).
- Trigger: `--trigger LINE=rising|falling|both|high|low`, repeatable; levels on any lines AND an edge
  on one line. Without `--trigger` the capture starts at once (a software trigger). The FPGA keeps
  `pre + 1` samples before an edge: `trigger_index` is the first sample at the new level, time 0 of
  the files and of the result.
- `--timeout` is the wait for the trigger (E_TIMEOUT); the samples of the capture come on top. A
  capture ended early (timeout, a signal) is ended by a software trigger, and the FPGA then still
  writes the `--post` samples: at a low rate with a large `--post` that takes post / rate.
- Files: `rle` (the words of the FPGA as la_pro keeps them: a byte count - 1, a byte of the lines),
  `vcd` (PulseView, GTKWave; a `trigger` wire marks the trigger), `csv` (one row per change).
  `--decoded-out` writes every decoded item as CSV; the result has the first 20 of each decoder.
- `--decode-file` runs the decoders on an rle file without the board (`--rate` of the capture).
- The DMA ring is the reserved memory (32 MB on the bench boards): a signal that changes at every
  sample fills it with 16 M samples; a quiet signal takes a word per 256 samples.
- It takes the `la` lock.

Decoders and their keys (`--decode TYPE:KEY=VALUE,...`; the values shown are the defaults, LINE is DIN0..DIN7):

    uart:rx=LINE,tx=LINE,baud=9600,bits=5|6|7|8|9,parity=none|even|odd|zero|one,stop=0|0.5|1|1.5|2,order=lsb|msb,invert=no|yes
    spi:clk=LINE,mosi=LINE,miso=LINE,cs=LINE,cpol=0,cpha=0,bits=8,cs_active=low|high,order=msb|lsb,invert=no|yes
    i2c:scl=LINE,sda=LINE,address=shifted|unshifted,invert=no|yes
    can:rx=LINE,bitrate=1000000,fd_bitrate=2000000,sample_point=87.5,invert=no|yes

## Actions

| Action | What |
|---|---|
| `--capture` (default) | One capture (the default action) |
| `--decode-file` | Run the --decode decoders on an rle file (--in) at --rate; no board needed |
| `--status` | The FPGA image and who holds the logic analyzer; takes nothing |
| `--restore-fpga` | Load the FPGA image v0.94 again (the image of the other tools) |

## Options

For a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.


**Capture**

| Option | Value | What |
|---|---|---|
| `--rate` | float (Hz) 1..250000000 | Sample rate: the FPGA clock (125 MHz; 122.88 MHz SDRlab, 250 MHz 250-12) / a whole decimation 1..1024, the nearest one |
| `--decimation` | uint 1..1024, default 1 | Decimation: the sample rate is the FPGA clock / decimation |
| `--pre` | size (samples) 0..67108863, default 0 | Samples before the trigger (the FPGA keeps one more: the trigger sample is the (pre + 1)th) |
| `--pre_time, --pre-time` | duration (s) | The same as a time (rounded to samples) |
| `--post` | size (samples) 1..67108863, default 1000000 | Samples from the trigger on, the trigger sample with them (pre + post samples in all) |
| `--post_time, --post-time` | duration (s) | The same as a time (rounded to samples) |
| `--mode` | basic\|pro, default basic | pro: every input inverted in the FPGA (la_pro with an external unit) |

**Trigger**

| Option | Value | What |
|---|---|---|
| `--trigger` | DIN0\|DIN1\|DIN2\|DIN3\|DIN4\|DIN5\|DIN6\|DIN7 | LINE=rising\|falling\|both\|high\|low: an edge on one line, levels on any; all must hold (none: start at once) |

**FPGA**

| Option | Value | What |
|---|---|---|
| `--load_fpga, --load-fpga` | flag | Load the image 'logic' if another one is loaded and nothing holds the board; it stays loaded |

**Decoders**

| Option | Value | What |
|---|---|---|
| `--decode` | string | TYPE:KEY=VALUE,... e.g. uart:rx=DIN0,baud=115200 (see the description) |
| `--decoded_out, --decoded-out` | path | Every decoded item into this CSV file (the result has the first 20) |
| `--in` | path | The rle file of --decode-file (rp-la --out x.rle, or la_pro's /tmp/logic/rle_logic_data.bin) |

**Other**

| Option | Value | What |
|---|---|---|
| `--timeout` | duration (s), default 10 | How long to wait before giving up with E_TIMEOUT: 500ms, 10s, 2min |

**Output**

| Option | Value | What |
|---|---|---|
| `--out` | path | Write the data to this file on the board (whole or not at all), or send it to a host: tcp://HOST:PORT. Without it the result has only the summary |
| `--format` | rle\|vcd\|csv | Format of --out (rle, vcd, csv); by default from the extension, else rle |
| `--force` | flag | Replace a file that is there |
| `--sha256` | flag | Compute the SHA-256 of the data (files[].sha256; slower: 38 MB/s on the board) |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
rp-la --load-fpga --post 100k --json
```
Load 'logic' if needed, 100000 samples now: levels, edges, frequency of every line

```
rp-la --trigger DIN0=rising --pre 1000 --post 1M --rate 25M --timeout 5s --json
```
Wait up to 5 s for a rising edge on DIN0, 1000 samples before it

```
rp-la --trigger DIN1=falling --trigger DIN2=low --out /root/cap.vcd --json
```
A falling edge on DIN1 while DIN2 is low; the capture as VCD

```
rp-la --trigger DIN0=falling --post 200k --rate 5M --decode uart:rx=DIN0,baud=115200 --json
```
Decode UART on DIN0

```
rp-la --decode-file --in /root/cap.rle --rate 125M --decode spi:clk=DIN0,mosi=DIN1,cs=DIN3 --json
```
Decode SPI in a capture file

```
rp-la --restore-fpga --json
```
Load v0.94 again for the other tools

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
| `files[].path` | string |  | capture | The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out |
| `files[].format` | string |  | capture | bin (the BIN stream file of rpsa_client) or csv |
| `files[].size_bytes` | uint | B | capture | Bytes written or sent |
| `files[].sha256` | string or null |  | capture | SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256 |
| `files[].path` | string |  | decode_file | The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out |
| `files[].format` | string |  | decode_file | bin (the BIN stream file of rpsa_client) or csv |
| `files[].size_bytes` | uint | B | decode_file | Bytes written or sent |
| `files[].sha256` | string or null |  | decode_file | SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256 |
| `capture.rate_hz` | float | Hz | capture | Sample rate |
| `capture.decimation` | uint |  | capture | Decimation |
| `capture.pre_samples` | uint | samples | capture | Samples before the trigger, as asked |
| `capture.post_samples` | uint | samples | capture | Samples from the trigger on |
| `capture.samples` | uint | samples | capture | Samples in the capture (fewer than pre + post if the DMA ring overflowed) |
| `capture.words` | uint |  | capture | RLE words of the capture (2 bytes each) |
| `capture.trigger_index` | uint |  | capture | The trigger sample (the first sample is 0): of an edge its first sample at the new level; pre + 1 in a whole capture |
| `capture.trigger` | string |  | capture | The trigger as given (DIN0=rising,DIN2=high), or now |
| `capture.triggered_by` | string |  | capture | trigger (the condition held) or software (now) |
| `capture.mode` | string |  | capture | basic or pro |
| `capture.waited_s` | float | s | capture | From the start to the end of the capture |
| `capture.duration_s` | float | s | capture | Samples / rate |
| `capture.fpga_image` | string |  | capture | The FPGA image it ran on |
| `capture.replaced_image` | string or null |  | capture | The image --load-fpga replaced; null if it loaded nothing |
| `lines[].line` | string |  | capture | DIN0..DIN7 |
| `lines[].pin` | string |  | capture | DIO0_P..DIO7_P |
| `lines[].first` | uint |  | capture | Level at the first sample |
| `lines[].last` | uint |  | capture | Level at the last sample |
| `lines[].rising_edges` | uint |  | capture | Rising edges |
| `lines[].falling_edges` | uint |  | capture | Falling edges |
| `lines[].first_edge_s` | float or null | s | capture | Its first edge from the trigger; null without edges |
| `lines[].last_edge_s` | float or null | s | capture | Its last edge from the trigger; null without edges |
| `lines[].frequency_hz` | float or null | Hz | capture | From its rising edges (2 or more); null otherwise |
| `lines[].high_pct` | float | % | capture | Part of the capture it is high |
| `decoders[].name` | string |  | capture | uart, spi, i2c or can |
| `decoders[].settings` | string |  | capture | --decode as given |
| `decoders[].packets` | uint |  | capture | Items it decoded (bytes, words, bits of the frame) |
| `decoders[].errors` | uint |  | capture | Items that are errors of the protocol (parity, start, stop bit; CAN form and stuffing) |
| `decoders[].first[].time_s` | float | s | capture | Its start from the trigger (from the first sample of a file without --pre) |
| `decoders[].first[].duration_s` | float | s | capture | Its length |
| `decoders[].first[].line` | string |  | capture | The signal: rx, tx, mosi, miso, sda, ... |
| `decoders[].first[].annotation` | string |  | capture | What it is (librp-la): Data, Start bit, Parity error, ... |
| `decoders[].first[].value` | uint |  | capture | Its value |
| `decoders[].first[].bits` | float | bit | capture | Bits it holds |
| `decoders[].first[].error` | bool |  | capture | An error of the protocol |
| `file.rate_hz` | float | Hz | decode_file | The sample rate it was decoded at |
| `file.samples` | uint | samples | decode_file | Samples in the file |
| `file.words` | uint |  | decode_file | RLE words in the file |
| `decoders[].name` | string |  | decode_file | uart, spi, i2c or can |
| `decoders[].settings` | string |  | decode_file | --decode as given |
| `decoders[].packets` | uint |  | decode_file | Items it decoded (bytes, words, bits of the frame) |
| `decoders[].errors` | uint |  | decode_file | Items that are errors of the protocol (parity, start, stop bit; CAN form and stuffing) |
| `decoders[].first[].time_s` | float | s | decode_file | Its start from the trigger (from the first sample of a file without --pre) |
| `decoders[].first[].duration_s` | float | s | decode_file | Its length |
| `decoders[].first[].line` | string |  | decode_file | The signal: rx, tx, mosi, miso, sda, ... |
| `decoders[].first[].annotation` | string |  | decode_file | What it is (librp-la): Data, Start bit, Parity error, ... |
| `decoders[].first[].value` | uint |  | decode_file | Its value |
| `decoders[].first[].bits` | float | bit | decode_file | Bits it holds |
| `decoders[].first[].error` | bool |  | decode_file | An error of the protocol |
| `image` | string or null |  | status | The FPGA image (loaded_fpga.inf); null if none |
| `logic_image` | bool |  | status | The image 'logic' is loaded |
| `ready` | bool |  | status | A capture can start now: 'logic' loaded and nobody holds it |
| `busy_by` | string or null |  | status | Who holds it, or what to load; null if ready |
| `image` | string |  | restore_fpga | The FPGA image now |
| `replaced_image` | string or null |  | restore_fpga | The image it replaced; null if v0.94 was loaded already |
