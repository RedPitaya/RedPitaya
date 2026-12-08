# rp-acquire

Captures the fast ADC inputs: waits for a trigger at most `--timeout`, returns a summary of every
input (levels, frequency, duty, a preview), writes the samples to a file (BIN v1 or CSV, or over
TCP to a host) or prints them. Built on rp-cli and librp through `../rp-scope-common`. The old
`acquire` and `acquire_p` are separate tools and stay as they were.

- Every capture starts from `rp_AcqReset`: what a web application or another tool left (averaging,
  filters, split mode, AXI) does not change it. It does not reset the generator.
- `--triggerN` arms every input by its own trigger (the split mode of `acquire_p`); the level goes
  into the comparator of the source input. The split mode is off again at the end.
- `--series --count N --interval T` captures N times, every capture with the FPGA clock at its
  trigger; `--out` writes one BIN file (the captures as blocks with the wait between them).
- `--trigger awg_pe` captures from the start of the generator (output 1); `rp-measure` uses it.
- `--axi` captures into the DMA memory (more than 16384 samples); the buffers go where no output
  plays from (`rp-generate --axi`).
- After a timeout or an interrupt the trigger is disarmed (no capture in the background).
- `--status` shows the acquisition registers, who holds the board and the DMA memory in use.
- It takes the `fast_adc` lock; E_BUSY while another program holds the board.
