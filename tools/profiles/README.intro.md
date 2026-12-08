# profiles

Shows the hardware profile of the board (model, ADC and DAC, inputs and outputs, the FPGA
configuration) from hw-profiles, and the values the user can override for this board model.
Built on rp-cli (`--json`, `--describe`, exit codes).

- The text output of `-f`, `-i`, `-n`, `-c`, `-v` and `-p` is read by the scripts of the OS
  (`overlay.sh` and others) and stays as it is; in the text mode a failing action keeps the old
  exit code of hw-profiles (2..6).
- With `--json` and no action it prints the whole profile as one JSON line.
- `-w KEY VALUE` and `-r KEY` change the user-defined values in `/etc/redpitaya` (needs root): the
  ADC and DAC rates, the analyzer rate, the low-pass filters, the generator speed limits.
- `--status` shows who holds the board: the loaded FPGA image, a web application, the SCPI and
  streaming servers, the lease and the locks of the console tools.
- `-pa` and `-t` (all board models) have no JSON form.
