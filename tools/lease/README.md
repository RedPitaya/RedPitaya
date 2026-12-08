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

## Actions

| Action | What |
|---|---|
| `-s --show` (default) | Show the lease (no token needed) |
| `--take` | Take the lease (or take it again with your token); prints the token |
| `--renew` | Extend your lease to --ttl seconds from now |
| `--release` | End your lease |
| `--break` | End anyone's lease (logged with --reason) |

## Options


**Other**

| Option | Value | What |
|---|---|---|
| `--owner` | string | Who takes the lease; default: the user and the host the ssh session comes from |
| `--client` | string | The MCP client of the owner |
| `--purpose` | string | What the board is leased for |
| `--ttl` | duration (s) 1..86400 | How long the lease lasts: 600, 10min, 2h (needed by --take and --renew) |
| `--reason` | string | Why the lease is broken (needed by --break) |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
lease --json
```
Who holds the board, until when, for what

```
lease --take --owner agent@host --client claude --purpose loop_test --ttl 10min --json
```
Take the lease for 10 minutes; keep the token

```
lease --renew --ttl 600
```
Another 10 minutes from now (RP_LEASE_TOKEN set; a bare number is seconds)

```
lease --release
```
End the lease (RP_LEASE_TOKEN set)

```
lease --break --reason agent_hung
```
End someone else's lease

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_GENERIC | See the error message. |
| 2 | E_PARAM | Check the options: run the tool with --help or --describe. |
| 3 | E_RANGE | The value is out of range for this board model: see details.range. |
| 4 | E_BUSY | The device is used by another application or process: see details.owner. |
| 6 | E_HW | Hardware or driver error: see details.call. |
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `leased` | bool |  | show | There is a lease on file (active or expired) |
| `owner` | string or null |  | show | Who holds the lease |
| `client` | string or null |  | show | The MCP client of the owner |
| `purpose` | string or null |  | show | What the board is leased for |
| `since` | int or null |  | show | When the lease was taken (unix time) |
| `until` | int or null |  | show | When the lease ends (unix time) |
| `active` | bool or null |  | show | The lease has not ended |
| `remaining_s` | int or null | s | show | Seconds left |
| `token` | string |  | take | Pass it to every tool in RP_LEASE_TOKEN |
| `taken_over` | any or null |  | take | The expired lease of another owner this one replaced |
| `owner` | string or null |  | take | Who holds the lease |
| `client` | string or null |  | take | The MCP client of the owner |
| `purpose` | string or null |  | take | What the board is leased for |
| `since` | int or null |  | take | When the lease was taken (unix time) |
| `until` | int or null |  | take | When the lease ends (unix time) |
| `active` | bool or null |  | take | The lease has not ended |
| `remaining_s` | int or null | s | take | Seconds left |
| `until` | int |  | renew | When the lease ends (unix time) |
| `remaining_s` | int | s | renew | Seconds left |
| `released` | bool |  | release | A lease was ended (false: there was none) |
| `broken` | any or null |  | break | The lease that was ended, or null |
| `reason` | string |  | break | The reason given |
