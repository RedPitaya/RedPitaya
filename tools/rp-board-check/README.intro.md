# rp-board-check

Tells whether the board is free for a program that loads its own FPGA image: exit 0 free, E_BUSY
held, with every holder named. Built on rp-cli (`--json`, `--describe`, exit codes).

- Used by the services that load an FPGA image (`ExecCondition=` of `redpitaya_streaming` and
  `redpitaya_scpi`) and by scripts.
- Holders: the lease of another owner, a web application, the SCPI server, the streaming server, a
  console tool working on the board (its subsystem lock). The loaded image itself is no holder:
  the caller replaces it.
- It reads files only (`/tmp`, `/proc`, `/run/redpitaya`) and changes nothing but `--report` and
  `--token-file`.
- The lease owner passes the token in `RP_LEASE_TOKEN` or, for a service started by nginx, in
  `--token-file` (read and removed).
