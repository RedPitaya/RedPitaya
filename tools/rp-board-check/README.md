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


## Options


**Other**

| Option | Value | What |
|---|---|---|
| `--image` | string | The FPGA image the caller loads: stream_app, v0.94, logic, ... |
| `--for` | string, default a program | Who asks, for the messages: "the streaming server" |
| `--report` | path | Also write the result (the JSON result of --json) to this file, atomically (its directory must exist) |
| `--token_file, --token-file` | path | A file with the lease token of the caller; read and removed |

Standard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.

## Examples

```
rp-board-check --image stream_app --for streaming-server --json
```
Can the streaming server take the FPGA now?

```
rp-board-check --image v0.94 --for scpi-server --report /run/redpitaya/scpi/start_check.json
```
The check of redpitaya_scpi.service before it loads v0.94

## Exit codes

| Code | Name | What to do |
|---|---|---|
| 0 | OK |  |
| 1 | E_GENERIC | See the error message. |
| 2 | E_PARAM | Check the options: run the tool with --help or --describe. |
| 3 | E_RANGE | The value is out of range for this board model: see details.range. |
| 4 | E_BUSY | The device is used by another application or process: see details.owner. |
| 9 | E_INTERNAL | Internal error of the tool: report it to the developers. |
| 10 | E_IO | The output could not be written: check that stdout is open and the disk is not full. |
| 130 | E_INTERRUPTED | Interrupted by a signal. |

With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).

## Result

| Field | Type | Unit | Action | What |
|---|---|---|---|---|
| `free` | bool |  |  | Nobody holds the board |
| `image` | string or null |  |  | The loaded FPGA image (loaded_fpga.inf); null if none |
| `needed` | string |  |  | --image |
| `for` | string |  |  | --for |
| `time` | string |  |  | When it was checked (UTC, ISO 8601) |
| `holders[].kind` | string |  |  | lease, web_app, service or tool |
| `holders[].message` | string |  |  | Who holds the board |
| `holders[].remedy` | string |  |  | How to free it |
| `holders[].details` | any |  |  | For programs: the application, the unit, the tool and its pid, the lease owner |
