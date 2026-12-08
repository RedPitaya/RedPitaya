# lease

Leases the board to one owner at a time, seen by every host that talks to it. Built on rp-cli
(`--json`, `--describe`, exit codes).

- Under a lease that is not theirs, the tools that drive the FPGA (rp-generate, rp-acquire,
  rp-measure, rp-la, dio) end with E_BUSY; reading tools are not stopped.
- `--take` prints a token; the owner passes it to every tool in the environment variable
  `RP_LEASE_TOKEN` (`--renew` and `--release` need it as well).
- The lease is kept in `/run/redpitaya` (a reboot ends it) and ends by itself after `--ttl`; an
  expired lease is taken over by the next `--take`.
- `--break` ends anyone's lease and logs `--reason`.
