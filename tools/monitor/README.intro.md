# monitor

`monitor` reads the analog monitoring of the Zynq (XADC: temperature, supply voltages), the slow
analog inputs and outputs, the identity of the board (FPGA configuration, device tree, model),
measures the FPGA clock, sets the slow DAC and reads and writes 32-bit FPGA registers through
`/dev/mem`.

## Two command lines

- **The old one** (no argument starting with `--`) runs the old code: `monitor ADDR`,
  `ADDR-COUNT`, `ADDR VALUE`, `ADDR w VALUE`, `-ams`, `-ams_graph`, `-sdac`, `-c`, `-f`, `-d`, `-n`,
  `-i`, `-ph`, `-posc`, `-pasg`, `-pasg_ch1`, `-pasg_ch2`, `-pams`, `-pdaisy`, `-r`. The factory test
  scripts and the OS scripts (`getsysinfo.sh`, `bug_report.sh`) parse its output: stdout, stderr and
  the exit codes of these forms stay byte for byte as they were. Three old defects are fixed: a
  command line that matches no form prints `Invalid arguments` and the usage to stderr, exit 1 (it
  mapped the page of address 0 and exited 0); `ADDR-COUNT` reads across a page (it wrapped to the
  start of the page); `-sdac` with a word that is not a number prints `Invalid voltage: WORD`, exit 1,
  and sets nothing (it set 0 V).
- **The new one** (rp-cli): any argument starting with `--` selects it. `--json`, `--describe`,
  `--help`, the long names of the actions, `--read ADDR [COUNT]` and `--write ADDR VALUE`. The old
  single-dash action names work there too (`monitor -ams --json`). Without `--json` an action prints
  what its old form prints.

`--write` is `destructive`: it writes any physical address without a check. `--read` and `--write`
take a 4-byte aligned address and stay inside one 4 KiB page. `--write` and `--sdac` stop with
`E_BUSY` under another owner's lease (`RP_LEASE_TOKEN` of the owner lets them through); the FPGA image,
the web application and SCPI are not checked and no lock is taken. The old forms are not checked.
