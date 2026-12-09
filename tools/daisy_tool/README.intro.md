# daisy_tool

The daisy chain (SATA) connectors and the trigger output from the console: trigger sync, clock
sync, DIO0_N as a trigger output of the acquisition or of the generator, and the debouncers of
the external trigger.

- The old form (`-e`, `-c`, `-o`, `-t`, `-a`, `-g`, `-d`) works as before, by the old code. An
  argument that starts with `--` selects the named form, built on rp-cli (`--json`, `--describe`,
  exit codes) and librp.
- The settings are FPGA registers: they stay after the tool ends and are not reset by it.
- Clock sync exists only on models with a daisy chain clock (E_UNSUPPORTED on the others);
  `--dac-debounce` and `--trigger-out dac` need a model with a DAC.
- The named form needs the v0.94 image, ends with E_BUSY while a web application, the SCPI or
  streaming server or another lease holds the board, and takes the `fast_adc`/`fast_dac` locks of
  what it changes.
- `--json` also gives the registers as the FPGA holds them (`registers.*`): the external trigger
  register (housekeeping 0x1000, reserved bits included), the two debouncers in clocks and the
  transmitter and receiver bits of the clock sync. They need a librp with
  `rp_GetDaisyChainTrigReg`, `rp_GetDaisyChainClockSyncTxRx`, `rp_AcqGetExtTriggerDebouncerRaw`
  and `rp_GenGetExtTriggerDebouncerRaw`.
