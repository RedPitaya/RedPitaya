# rp-measure

Stimulus -> response in one call: an output generates the stimulus, the inputs are captured from
its start, and every input gets the amplitude and phase at the stimulus frequency (a DFT over whole
periods), the gain and phase shift against the reference and the delay. Built on rp-cli and the
same code as rp-generate and rp-acquire (`../rp-scope-common`). Frequency sweeps (Bode plots) are
the job of `bode`.

- The capture waits for the trigger of the generator, then the output starts: sample `pre` is the
  start of the stimulus. The FPGA gives that trigger from output 1 only: with `--channel 2` output 1
  restarts together with it (a warning if it was on; E_PARAM if it waits for an external trigger).
- The reference is the given sine (`--reference nominal`, the default) or a measured input
  (`--reference N`, e.g. output 1 looped to input 1): the latter takes out the path of the board.
- The delay: for a sine the time its phase lags the reference (within half a period, a lead is negative); for another
  waveform the 50 % point of the first move of the input.
- The decimation is chosen for `--periods` (10) in `--samples` (16384) unless given.
- The output is off afterwards (amplitude and offset 0) unless `--keep`; the state file of
  rp-generate is updated, so `rp-generate --status` knows.
- It takes the `fast_dac` and `fast_adc` locks.
