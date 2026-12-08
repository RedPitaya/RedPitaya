# rpsa_client

The streaming client: finds the boards on the network, sets them up, streams their ADC into files
here, plays a file on their DAC, records their GPIO input and plays a file on their GPIO output.
It runs on the host (Linux, Windows) and talks to the streaming server of the
boards (ports 18900-18905, broadcast on 18902). It has its own option table (`option_table.cpp`)
and the same `--describe` format as the console tools on rp-cli.

- The first option is the mode: `-d` detect, `-c` config, `-r` remote, `-s` stream, `-o` DAC,
  `-G` GPIO. `--help MODE` shows the options of one mode, `--help keys` the settings of the boards.
- `--json` writes events as JSON Lines on stdout (start, progress every second, part, error,
  done, board, summary); the last one is always `exit`, with the exit code.
- The options are grouped by mode; an option of several modes is under "Common". The options a
  mode takes are the `options` of its action in `--describe`; `--help MODE` shows them.

## Actions

| Action | What |
|---|---|
| `-d --detect` | Find the boards on the network (they announce themselves on UDP port 18902) |
| `-c --config` | Read and write the settings of the boards |
| `-r --remote` | Start and stop the streams of the boards (the data goes to another client or to files on the board) |
| `-s --streaming` | Stream the ADC of the boards into files here |
| `-o --out_streaming --out-streaming` | Play a file here on the DAC of the boards |
| `-G --gpio` | Record the GPIO input of one board here, play a file on its GPIO output |

## Options


**Common**

| Option | Value | What |
|---|---|---|
| `--reply-timeout` | duration (ms) 1..3600000, default 10s | How long an answer of a board is waited for: milliseconds, or 500ms, 5s, 1m |
| `-h, --hosts` | string | The boards: IPv4 addresses separated by commas (default: the first board that answers the broadcast) |
| `-v, --verbose` | flag | report every step |
| `-t, --timeout` | duration (ms) 1..268435455 | remote: how long start_stop and start_stop_dac run (default 1000 ms); stream, gpio: stop after this time (default: until Ctrl+C) |
| `-l, --limit` | uint (samples) 1..18446744073709551616 | stream: stop after this many samples per channel; gpio: stop the input after this many samples (default: no limit) |
| `-r, --repeat` | string, default 1 | How many times the file plays: 1-1000000 or inf |

**Detect (-d)**

| Option | Value | What |
|---|---|---|
| `-t, --timeout` | duration (ms) 1..3600000, default 5s | How long to listen for the boards: seconds, or 500ms, 5s |

**Config (-c)**

| Option | Value | What |
|---|---|---|
| `-g, --get` | V\|V1\|VV\|F | Read all the settings: V JSON, V1 JSON of the values only, VV a table with the meaning of the values, F into configs/config_<IP>.json here |
| `-s, --set` | M\|F | Write all the settings of --config_file to the boards: M for now, F also into the config file of the board |
| `-f, --config_file, --config-file` | path, default config.json | the settings to write (default config.json) |
| `-i` | string | NAME reads a setting, NAME=VALUE writes it (the value is all after the first =); several run in their order over one connection |
| `-w, --write` | flag | with -i NAME: also into configs/config_<IP>.json here; with -i NAME=VALUE: also into the config file of the board |

**Remote (-r)**

| Option | Value | What |
|---|---|---|
| `-m, --mode` | start\|stop\|start_stop\|start_dac\|stop_dac\|start_stop_dac\|start_gpio_in\|stop_gpio_in\|start_gpio_out\|stop_gpio_out\|watch\|status | The command: start/stop the ADC, DAC, GPIO input or output stream; start_stop and start_stop_dac stop after --timeout; watch follows the recordings on the SD cards; status prints them once |

**Stream (-s)**

| Option | Value | What |
|---|---|---|
| `-f, --format` | tdms\|wav\|csv\|bin | The format of the files |
| `-d, --dir` | path, default . | where the files go (default: here) |
| `-m, --mode` | raw\|volt, default raw | raw: the ADC codes; volt: volts as floating point |
| `--limit-time` | duration (s) 0..31622400 | stop the file after T of the time line of the stream (trigger waits count): seconds, or 90s, 10m, 2h; taken at a buffer. A trigger that never comes: the file ends on the clock about 2 s after T |
| `--limit-size` | size (B) >= 1 | stop before the data of the file would go over SIZE: bytes, or 500M, 2G |
| `--split` | string | The file in parts of SIZE (1M or more: 500M, 1G) or of a time (30s, 5m, 1h; a number alone is seconds) |
| `--tdms_time, --tdms-time` | flag | tdms: a column with the time of every sample (8 bytes each); without it the time is in the channel properties and the group Buffers |

**DAC (-o)**

| Option | Value | What |
|---|---|---|
| `-f, --format` | tdms\|wav\|bin | The format of the file to play |
| `-d, --data` | path | the file to play |

**GPIO (-G)**

| Option | Value | What |
|---|---|---|
| `--in` | path | record the input: bin (the BIN stream file), csv (a row where the lines change) or vcd (a value change dump for a waveform viewer) |
| `-f, --format` | bin\|csv\|vcd | the format of --in, else its extension |
| `--out` | path | play a BIN stream file: a GPIO recording or GPIO output words |
| `--gaps` | flag | play the samples a recording lost or waited for a trigger (the lines hold their level), so that it plays in its own time |

Standard options: `--json`, `--quiet`, `--help`, `--describe`, `--version`.

## Examples

```
rpsa_client -d --json
```
Find the boards (a board event per board)

```
rpsa_client -c -h 192.168.1.10 -i channel_state_1=ON -i adc_decimation=64
```
Set two settings of a board

```
rpsa_client -s -h 192.168.1.10 -f bin -t 10s --json
```
10 s of the ADC into a BIN file here, the events as JSON Lines

```
rpsa_client -o -h 192.168.1.10 -f wav -d signal.wav -r inf
```
Play a WAV file on the DAC until Ctrl+C

```
rpsa_client -r -h 192.168.1.10 -m status
```
The recordings on the SD card of a board

```
rpsa_client -G -h 192.168.1.10 --in lines.vcd -t 10s
```
10 s of the GPIO input as VCD

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_USAGE | Fix the command line: rpsa_client --help MODE |
| 2 | E_NOBOARD | No board found or connected: check the address, the network and that the streaming server runs on the board |
| 3 | E_FAILED | The board refused or the stream failed: see the error message (and the error event of --json) |
| 130 | E_INTERRUPTED | Stopped by Ctrl+C or SIGTERM; the files written so far are closed |
