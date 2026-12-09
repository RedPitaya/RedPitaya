# monitor

`monitor` reads the analog monitoring of the Zynq (XADC: temperature, supply voltages), the slow
analog inputs and outputs, the identity of the board (FPGA configuration, device tree, model),
measures the FPGA clock, sets the slow DAC and reads and writes 32-bit FPGA registers through
`/dev/mem`.

## Two command lines

- **The old one** (no argument starting with `--`) runs the old code unchanged: `monitor ADDR`,
  `ADDR-COUNT`, `ADDR VALUE`, `ADDR w VALUE`, `-ams`, `-ams_graph`, `-sdac`, `-c`, `-f`, `-d`, `-n`,
  `-i`, `-ph`, `-posc`, `-pasg`, `-pasg_ch1`, `-pasg_ch2`, `-pams`, `-pdaisy`, `-r`. The factory test
  scripts and the OS scripts (`getsysinfo.sh`, `bug_report.sh`) parse its output: stdout, stderr and
  the exit codes stay byte for byte as they were, also for odd forms.
- **The new one** (rp-cli): any argument starting with `--` selects it. `--json`, `--describe`,
  `--help`, the long names of the actions, `--read ADDR [COUNT]` and `--write ADDR VALUE`. The old
  single-dash action names work there too (`monitor -ams --json`). Without `--json` an action prints
  what its old form prints.

`--write` is `destructive`: it writes any physical address without a check. `--read` and `--write`
take a 4-byte aligned address and stay inside one 4 KiB page. monitor does not check who else uses
the FPGA (web application, SCPI, lease) and takes no lock.
