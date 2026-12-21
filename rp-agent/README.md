# rp-agent-mcp

An MCP server that lets an AI agent (Claude Code, Claude Desktop or any MCP client) work with
Red Pitaya boards. The server runs on your PC. It calls the console tools of a board
(`rp-generate`, `rp-acquire`, `rp-measure`, `profiles`, `lease` ...) with `--json` over ssh and
offers them as MCP tools with schemas made from the `--describe` of each tool for the model of
the board.

```
MCP client --stdio, JSON-RPC 2.0--> rp-agent-mcp (your PC) --ssh--> board: rp-* --json
```

- Python 3.10 or newer, no dependencies outside the standard library.
- The system `ssh` with key login to the board (`setup` below makes it).
- Linux, macOS and Windows (on Windows without ssh connection sharing: every call opens a
  connection).

## Install

The board carries the server of its own build, so the schemas match its tools, and tells how to
install it at `http://<board>/agent` (Markdown; `?format=json` for programs). The simplest start
is to tell the agent: "Read http://<board>/agent and follow it". The page and the package under
`http://<board>/rp-agent/` need no web login. By hand:

```
pip install --user http://<board>/rp-agent/rp_agent-<version>-py3-none-any.whl
rp-agent-mcp --version
```

`http://<board>/rp-agent/` lists the file and `SHA256SUMS`. With ssh already set up,
`scp root@<board>:/opt/redpitaya/share/rp-agent/rp_agent-*.whl .` works as well.

From a checkout of this repository: `pip install --user ./rp-agent` (the build copies
`tools/golden/describe` into the package). The ecosystem builds the wheel with `make rp_agent`
(offline, into `$(INSTALL_DIR)/share/rp-agent`).

## Set up a board

```
rp-agent-mcp setup 192.168.1.100 --alias rp1
```

`setup` makes `~/.ssh/id_ed25519` if there is none, installs it on the board (ssh asks for the
password of the board once; the server itself never takes a password), reads the model with
`profiles --json`, adds `[boards.rp1]` to `~/.config/rp-agent/config.toml` and, with `--alias`,
`Host rp1` to `~/.ssh/config`. It shows what it writes and asks first (`--yes`: no questions).
Running it again changes nothing. Options: `--user` (default root), `--key`, `--config`,
`--ssh-config`.

A board that already has key login needs no setup: any `Host rp*` of `~/.ssh/config` is found by
`rp_discover`, and every tool takes `board` as an ssh alias or `user@host`.

## Connect a client

Claude Code:

```
claude mcp add rp -- rp-agent-mcp
```

Claude Desktop and other clients with a JSON config (`mcpServers`):

```json
{
  "mcpServers": {
    "rp": { "command": "rp-agent-mcp", "args": [] }
  }
}
```

Add flags to `args` to allow more (see Safety). With the package not installed:
`"command": "python3", "args": ["-m", "rp_agent"], "env": {"PYTHONPATH": "<checkout>/rp-agent/src"}`.

Ask the agent, for example: "On rp1 play a 25 kHz sine of 1 Vpp on OUT1, capture IN1 and check
the frequency within 1 %".

## Tools

The order the server suggests to the agent: `rp_board_info` (the model; the board tools then get
the ranges of this model), `rp_lock`, the work, `rp_gen_stop`, `rp_release`.

| Tool | What it does |
|---|---|
| `rp_discover` | Boards from the config, `~/.ssh/config` (`Host rp*`), mDNS and the streaming broadcast; model and reachability of each |
| `rp_board_info` | Model, ecosystem, OS, calibration, facts (rates, channels, full scales); loads the schemas of the model |
| `rp_status` | Whether the board is free: lease, locks, web application, SCPI, streaming |
| `rp_lock`, `rp_release` | Take and give back the lease of the board (the token stays in the server, renewed while it runs, given back at exit) |
| `rp_gen_set`, `rp_gen_stop`, `rp_gen_status` | Fast DAC outputs: waveform, `freq`, `amplitude_vpp`, `offset`, bursts, sweeps, triggers |
| `rp_acq_capture` | Capture the fast ADC inputs: a summary per channel and the samples in a file of the run |
| `rp_measure` | Frequency, amplitude, RMS, duty ... of a captured run, computed on the PC from its file |
| `rp_compare` | A run against reference values with tolerances: pass/fail per item |
| `rp_measure_response` | Stimulus on an output, gain, phase and delay of the inputs (`amplitude_vpp`) |
| `rp_bode` | Gain and phase IN2/IN1 over a frequency sweep on OUT1 (`amplitude_peak_v`) |
| `rp_spectrum` | Spectrum peaks of the inputs, the spectrum in a file |
| `rp_lcr` | The LCR extension module |
| `rp_dio_set`, `rp_dio_get` | Digital pins, LEDs, slow analog outputs and inputs |
| `rp_la_capture` | Logic analyzer capture with decoders (needs the 'logic' FPGA image) |
| `rp_board_read` | Read-only: housekeeping, clocks, versions, FPGA, calibration, daisy chain, LEDs |
| `rp_stream_client`, `rp_stream_status` | Which streaming clients the board offers (download URLs), the state of the streaming service |
| `rp_runs`, `rp_help` | The runs on the PC; the full help and schema of any tool |

Every result carries the `rp-cli/1` envelope of the tool (also as JSON text in `content` for
clients that ignore `structuredContent`). Errors keep the exit code names of the tools
(`E_PARAM`, `E_RANGE`, `E_BUSY` with the holder, `E_TIMEOUT`, `E_HW`, `E_UNSUPPORTED`,
`E_TRANSPORT` for ssh) and a remedy.

Runs: every call that captures or drives is a run in `~/.local/share/rp-agent/runs/<id>/`
(`result.json`, the data files copied from the board and checked by sha256). `rp_measure` and
`rp_compare` work on runs, so an agent can measure again without touching the board.

## Safety

- No tools for updates, FPGA images, reboots, services or the EEPROM. Actions the tools mark as
  destructive (calibration writes ...) are hidden unless `--allow-destructive`.
- `rp_la_capture` loads the logic analyzer image only with `--allow-fpga-load`.
- Output limits: `amplitude_vpp/2 + |offset|` (peak for `rp_bode`) is checked on the PC against
  the full scale of the model, or lower limits of the config, before the board is touched.
- `--require-lease`: generator and capture actions only under a lease of this session.
- Another user's lease, a web application, SCPI or streaming on the board end a call with
  `E_BUSY` naming the holder; the server never stops them.
- A cancelled request (the client's cancel) stops the tool on the board (SIGTERM, the tool
  cleans up: trigger disarmed, lock freed).

## Extensions

A project can add its own board tool without changing the server: an extension file names the
tool, its golden `--describe` and the MCP tools made from it.

```sh
python3 -m rp_agent --extension /path/to/rp-agent-extension.json     # repeatable
```

or `extensions = ["/path/to/rp-agent-extension.json"]` in the config. The file:

```json
{
  "schema": "rp-agent-extension/1",
  "name": "pintest",
  "tools": [{"tool": "rp-pintest", "describe": "describe.json"}],
  "board_specs": [
    {"name": "rp_pintest_status", "tool": "rp-pintest", "actions": ["status", "coefs"]},
    {"name": "rp_pintest_run", "tool": "rp-pintest", "actions": ["run", "export"],
     "run": true, "files": true, "file_stem": "capture", "default_format": "csv"}
  ]
}
```

- `describe` is relative to the file; its `tool` must match. The MCP schema is built from it like
  for the ecosystem tools (the same `out` / `force` handling, runs and file copies).
- A spec takes the fields of the built-in ones: `name` (`rp_...`), `tool`, `actions`,
  `description`, `run`, `files`, `file_stem`, `default_format`, `run_actions`, `exclude`, `limits`,
  `amp_peak`, `fpga_gated`, `renames`. Unknown fields are an error.
- An extension cannot replace an ecosystem tool or a server tool, and two extensions cannot bring
  the same tool: the server does not start.
- Only the tools named in an extension are added to the whitelist; the safety rules above apply
  to them. The tool itself must be installed in `/opt/redpitaya/bin` of the board, otherwise
  `rp_board_info` lists it as missing.

## Config

`~/.config/rp-agent/config.toml` (flags win over it):

```toml
allow_destructive = false
allow_fpga_load = false
require_lease = false
runs_dir = "~/.local/share/rp-agent/runs"
max_runs = 500                 # oldest runs removed beyond these
max_bytes = 2000000000
lease_ttl_s = 600

[discover]
ssh_config = true              # Host entries of ~/.ssh/config matching ssh_pattern
ssh_pattern = "rp*"
mdns = true                    # avahi-browse, if installed
broadcast = true               # UDP 18902 of the streaming server

[limits]                       # default: the output full scale of the model
amplitude_v = 1.0
offset_v = 1.0

[boards.rp1]
host = "root@192.168.1.100"    # optional: an address other than the name
amplitude_v = 0.5              # a lower limit for this board (a sensitive load)
```

Other flags: `--config`, `--runs-dir`, `--lease-dir`, `--ssh`, `--no-multiplex`,
`--log-level`, `--log-file` (default `~/.local/state/rp-agent/log`), `--mock MODEL` (a simulated
board of that model, no ssh: for trying a client or writing tests).

## Troubleshooting

- `E_TRANSPORT`: `ssh -o BatchMode=yes <board> true` must work without a password; run `setup`.
- A tool missing or `E_UNSUPPORTED`: the board's ecosystem is older than the tool (see
  `rp_board_info` ecosystem) or the model has no such hardware.
- `E_BUSY`: `rp_status` shows the holder (lease, tool, web application, SCPI, streaming).
- The log: `~/.local/state/rp-agent/log`; `--log-level DEBUG` shows every ssh command.

## Development

```
cd rp-agent
python3 -m pytest              # host tests on a simulated board, no hardware
python3 -m rp_agent --mock STEM_125_14_v1_1   # a server on a mock board
```

The board tests are in the regression suite (`redpitaya-regress/src/host/agent.py BOARD`).
`tests/exchanges/` holds recorded client sessions (Claude Code 2.1.340) replayed by
`test_protocol.py`.
