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
