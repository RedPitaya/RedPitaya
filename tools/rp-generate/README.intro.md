# rp-generate

Generates a signal on the fast DAC outputs, shows what they generate and stops them. Built on
rp-cli (`--json`, `--describe`, exit codes) and librp through the layer in `../rp-scope-common`.
The old `generate` (the positional form of the production scripts) is a separate tool and stays
as it was.

- The generator keeps running after rp-generate ends; `--stop` sets amplitude and offset to 0 and
  turns the output off (a disabled output keeps its DC offset otherwise).
- `--status` compares the state file `/run/redpitaya/rp-generate/ch<N>` (written by rp-generate and
  rp-measure) with the registers: `on`, `off`, `ready` (set with `--no-start`), `changed_elsewhere`
  (the SCPI server or a web application changed it), `unknown`.
- Two outputs with different settings start together: set each with `--no-start`, then
  `--start --sync` (one register write turns both on, both restart in phase).
- `--trigger-now` starts the bursts of an internal trigger again.
- `--init-level`/`--last-level` are output levels (the FPGA adds the offset; rp-generate passes
  level - offset). On the SIGNALlab 250-12 the output stays at the offset before the first trigger.
- `--arb-file` takes a CSV of volts (one value per line) or a BIN v1 file (its first channel, by its
  scale); up to 16384 samples, or longer from the DMA memory with `--axi` (repeated to a multiple
  of 0x80 bytes, `--freq` through the decimation; the memory stays taken until `--stop`). The DMA
  memory is shared with `rp-acquire --axi`: the FPGA registers say which part is in use.
- It takes the `fast_dac` lock and ends with E_BUSY while a web application, the SCPI server, the
  streaming server, another tool or a lease holds the board.
