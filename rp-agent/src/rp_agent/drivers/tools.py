"""The MCP tools (design 3.5).

Host and board context: rp_discover, rp_board_info, rp_status, rp_lock, rp_release, rp_runs, rp_help.
Board tools generated from --describe (BOARD_SPECS): rp_gen_set, rp_gen_stop, rp_gen_status,
rp_acq_capture, rp_measure_response, rp_dio_set, rp_dio_get, rp_la_capture, rp_bode, rp_spectrum, rp_lcr.
Hand-made read-only tools: rp_board_read (monitor, calib, daisy_tool, led_control), rp_stream_client,
rp_stream_status. Host tools on the files of a run: rp_measure, rp_compare (core/measure.py). Their schemas come from the golden files of the baseline model
until a board is connected, then from that board (notifications/tools/list_changed).
"""

from __future__ import annotations

import hashlib
import json
import logging
import posixpath
import shlex
import threading
import time
from dataclasses import dataclass
from pathlib import Path

from rp_agent.core import binfile, errors
from rp_agent.core import measure as measure_mod
from rp_agent.core.config import Config
from rp_agent.core.golden import BASELINE_MODEL, Golden
from rp_agent.core.runs import Run, RunStore
from rp_agent.core.extensions import Extension, check_conflicts
from rp_agent.core.safety import BOARD_TOOLS, add_tools, board_tools, check_board
from rp_agent.core.schemas import ArgumentError, GeneratedTool, build_tool
from rp_agent.drivers import discover as discover_mod
from rp_agent.drivers.board import Board, BoardError, Boards
from rp_agent.drivers.lease import LeaseManager
from rp_agent.drivers.transport import HTTP_PATHS, STREAMING_STATE, Transport, inside_run_dir, remote_run_dir
from rp_agent.mcp.schema import coerce, validate
from rp_agent.mcp.server import CallContext, Server, ToolResult

log = logging.getLogger("rp_agent.tools")

BOARD_PROP = {"type": "string", "description": "The board: an ssh alias (~/.ssh/config) or user@host"}
RO = {"readOnlyHint": True, "destructiveHint": False, "idempotentHint": True, "openWorldHint": False}
CONF = {"readOnlyHint": False, "destructiveHint": False, "idempotentHint": False, "openWorldHint": False}
BASELINE_NOTE = "Ranges are of the baseline model until rp_board_info connects a board."
INFINITE_S = 24 * 3600.0


@dataclass(frozen=True)
class BoardSpec:
    name: str
    tool: str
    actions: tuple[str, ...] | None
    description: str
    run: bool = False        # writes runs/<id>/result.json
    files: bool = False      # the tool writes data files: --out into the run directory, --sha256
    file_stem: str = "data"
    limits: bool = False     # amplitude/offset limits of the host (3.7)
    amp_peak: bool = False   # amplitude is the peak (bode), not peak-to-peak
    run_actions: tuple[str, ...] | None = None  # the actions that make a run (None: all)
    default_format: str = "bin"
    exclude: tuple[str, ...] = ()               # options the server never offers
    fpga_gated: tuple[str, ...] = ()            # options/actions only with allow_fpga_load (3.7)
    renames: tuple[tuple[str, str], ...] = ()   # (tool option, MCP property): names that say the unit


BOARD_SPECS = (
    BoardSpec("rp_gen_set", "rp-generate", ("set", "start", "trigger_now"),
              "Generate a signal on a fast DAC output (rp-generate --set; start/trigger_now for outputs set "
              "with no_start). The output keeps running until rp_gen_stop.",
              run=True, limits=True, renames=(("amplitude", "amplitude_vpp"),)),
    BoardSpec("rp_gen_stop", "rp-generate", ("stop",), "Turn generator outputs off (amplitude and offset 0)."),
    BoardSpec("rp_gen_status", "rp-generate", ("status",), "What the generator outputs are set to."),
    BoardSpec("rp_acq_capture", "rp-acquire", ("capture", "series"),
              "Capture the fast ADC inputs: the summary per channel (frequency, peak-to-peak, RMS, ...) and the "
              "samples in a file of the run (runs/<id>/, BIN v1 or CSV, sha256 checked).",
              run=True, files=True, file_stem="capture"),
    BoardSpec("rp_measure_response", "rp-measure", None,
              "Drive an output with a stimulus and measure the inputs: amplitude, gain, phase, delay per input.",
              run=True, files=True, file_stem="measure", limits=True, renames=(("amplitude", "amplitude_vpp"),)),
    BoardSpec("rp_dio_set", "dio", ("set", "dir", "pulse", "reset", "aout"),
              "Drive the digital pins and LEDs (set PIN=0|1, dir, pulse, reset) or the slow analog outputs (aout)."),
    BoardSpec("rp_dio_get", "dio", ("get", "wait", "watch", "ain"),
              "Read the digital pins and LEDs (get), wait for a level, watch the changes for a time, or read "
              "the slow analog inputs (ain)."),
    BoardSpec("rp_la_capture", "rp-la", ("capture", "status", "restore_fpga"),
              "Logic analyzer: capture the digital lines (edges, frequency, duty per line, protocol decoders "
              "with decode) into a file of the run (rle/vcd/csv). Needs the 'logic' FPGA image; loading it "
              "(load_fpga, restore_fpga) is offered only when the server allows FPGA loads.",
              run=True, files=True, file_stem="la", run_actions=("capture",), default_format="rle",
              exclude=("decoded_out", "in"), fpga_gated=("load_fpga", "restore_fpga")),
    BoardSpec("rp_bode", "bode", None,
              "Bode analyzer: sweep a sine on OUT1 and measure gain and phase IN2/IN1 per frequency "
              "(points in the result, CSV in the run).",
              run=True, files=True, file_stem="bode", limits=True, amp_peak=True, default_format="csv",
              renames=(("amplitude", "amplitude_peak_v"),)),
    BoardSpec("rp_spectrum", "rp-spectrum", None,
              "Spectrum of the fast ADC inputs: peak frequency and level, noise floor per channel "
              "(the spectrum in a file of the run, CSV or BIN).",
              run=True, files=True, file_stem="spectrum", default_format="csv"),
    BoardSpec("rp_lcr", "lcr", None,
              "LCR meter (needs the LCR extension module): impedance, phase, L/C/R series and parallel, Q, D "
              "at a frequency.", run=True),
)
SPEC_BY_NAME = {s.name: s for s in BOARD_SPECS}

# The hand-made MCP tools (register): an extension cannot take these names either.
HAND_MADE = ("rp_discover", "rp_board_info", "rp_status", "rp_lock", "rp_release", "rp_runs", "rp_help",
             "rp_board_read", "rp_stream_client", "rp_stream_status", "rp_measure", "rp_compare")


def spec_from_dict(s: dict) -> BoardSpec:
    """A BoardSpec of an extension (fields checked by core/extensions.py)."""
    def tup(key):
        v = s.get(key)
        return None if v is None else tuple(v)
    return BoardSpec(s["name"], s["tool"], tup("actions"), s["description"], run=s.get("run", False),
                     files=s.get("files", False), file_stem=s.get("file_stem", "data"), limits=s.get("limits", False),
                     amp_peak=s.get("amp_peak", False), run_actions=tup("run_actions"),
                     default_format=s.get("default_format", "bin"), exclude=tuple(s.get("exclude") or ()),
                     fpga_gated=tuple(s.get("fpga_gated") or ()),
                     renames=tuple(tuple(r) for r in s.get("renames") or ()))


def apply_extensions(exts: list[Extension], golden: Golden | None) -> tuple[BoardSpec, ...]:
    """Whitelist the board tools of the extensions, give their --describe to the golden files (baseline
    schemas, rp_help, mock) and return their MCP tools. Raises ExtensionError on a name taken twice."""
    check_conflicts(exts, BOARD_TOOLS, set(SPEC_BY_NAME) | set(HAND_MADE))
    specs = []
    for ext in exts:
        add_tools(ext.tools)
        for tool, path in ext.tools.items():
            if path is not None and golden is not None:
                golden.add_describe(tool, path)
        specs += [spec_from_dict(s) for s in ext.specs]
        log.info("extension %s (%s): tools %s, MCP tools %s", ext.name, ext.path, ", ".join(ext.tools),
                 ", ".join(s["name"] for s in ext.specs))
    return tuple(specs)

# rp_board_read: source -> (tool, action, what it reads). Read-only actions only.
READ_SOURCES = {
    "monitor_ams": ("monitor", "ams", "XADC: temperature, supply voltages, slow analog inputs"),
    "monitor_clock": ("monitor", "clock", "the measured FPGA clock"),
    "monitor_versions": ("monitor", "versions", "versions: ecosystem, OS, FPGA image, device tree, model"),
    "monitor_fpga": ("monitor", "fpga", "the loaded FPGA image"),
    "monitor_read": ("monitor", "read", "32-bit registers: address (4-byte aligned), count words"),
    "calib_read": ("calib", "read", "calibration in use (factory=true: the factory zone)"),
    "daisy": ("daisy_tool", None, "daisy chain settings (trigger and clock sync, trigger out, debounce)"),
    "led": ("led_control", "get", "the board LEDs (MMC, HB, ETH): on or off"),
}
SERVER_EXCLUDED = ("sha256",)


class Tools:
    def __init__(self, server: Server, boards: Boards, golden: Golden | None, allow_destructive: bool = False,
                 *, config: Config | None = None, leases: LeaseManager | None = None,
                 runs: RunStore | None = None, ssh_config: Path | None = None,
                 extra_specs: tuple[BoardSpec, ...] = ()):
        self.server = server
        self.specs = BOARD_SPECS + tuple(extra_specs)
        self.spec_by_name = {s.name: s for s in self.specs}
        self.boards = boards
        self.transport: Transport = boards.transport
        self.golden = golden
        self.config = config or Config()
        self.allow_destructive = allow_destructive or self.config.allow_destructive
        self.leases = leases or LeaseManager(boards.transport, None)
        self.runs = runs
        self.ssh_config = ssh_config
        self._schema_source: dict[str, str] = {}
        self._reg_lock = threading.Lock()
        self._run_lock = threading.Lock()

    # --- registration ------------------------------------------------------------------------

    def register(self) -> None:
        s = self.server
        s.register_tool("rp_discover",
                        "Find boards: the server config, Host entries of ~/.ssh/config (rp*), mDNS and the "
                        "announcements of a running streaming server; each is asked for its model.",
                        {"type": "object", "properties": {
                            "boards": {"type": "array", "items": {"type": "string"},
                                       "description": "More addresses to try (ssh alias or user@host)"},
                            "timeout_s": {"type": "number", "minimum": 0.5, "maximum": 30, "default": 3,
                                          "description": "Time for each board to answer"},
                            "mdns": {"type": "boolean", "description": "Look on mDNS (default: config)"},
                            "broadcast": {"type": "boolean", "description": "Listen to UDP 18902 (default: config)"},
                        }, "additionalProperties": False},
                        self.discover, annotations=RO, title="Find boards")
        s.register_tool(
            "rp_board_info",
            "Connect to a board and describe it: model, ecosystem version, hardware profile, what holds the "
            "board, and which tools it has. Call it first for every board: the ranges of the other tools "
            "follow its model.",
            {"type": "object", "properties": {
                "board": BOARD_PROP,
                "refresh": {"type": "boolean", "default": False,
                            "description": "Read the --describe of the tools again instead of the cache"},
            }, "required": ["board"], "additionalProperties": False},
            self.board_info, output_schema=BOARD_INFO_OUTPUT, annotations=RO, title="Board info")
        s.register_tool("rp_status",
                        "What holds a board now: FPGA image, web application, SCPI/streaming servers, subsystem "
                        "locks, the lease (yours or not), the streaming server state.",
                        {"type": "object", "properties": {"board": BOARD_PROP}, "required": ["board"],
                         "additionalProperties": False},
                        self.status, annotations=RO, title="Board status")
        s.register_tool("rp_lock",
                        "Lease a board for this session (lease --take; renews a lease of ours). Other owners get "
                        "E_BUSY until it ends; the server renews it while it is used and releases it at exit.",
                        {"type": "object", "properties": {
                            "board": BOARD_PROP,
                            "ttl_s": {"type": "number", "minimum": 1, "maximum": 86400,
                                      "default": self.config.lease_ttl_s, "description": "Lease time, seconds"},
                            "purpose": {"type": "string", "description": "What the board is used for (others see it)"},
                        }, "required": ["board"], "additionalProperties": False},
                        self.lock, annotations=CONF, title="Lease a board")
        s.register_tool("rp_release", "Release the lease of this session on a board (lease --release).",
                        {"type": "object", "properties": {"board": BOARD_PROP}, "required": ["board"],
                         "additionalProperties": False},
                        self.release, annotations=CONF, title="Release a board")
        s.register_tool("rp_runs", "The last runs (runs/<id>/result.json): newest first, by board or tool.",
                        {"type": "object", "properties": {
                            "board": {"type": "string"}, "tool": {"type": "string",
                                                                  "description": "Board tool or rp_* name"},
                            "id": {"type": "string", "description": "One run: its whole result.json"},
                            "limit": {"type": "integer", "minimum": 1, "maximum": 500, "default": 20},
                        }, "additionalProperties": False},
                        self.list_runs, annotations=RO, title="Runs")
        s.register_tool(
            "rp_help",
            "Options, actions, ranges and examples of a board tool (from its --describe), for the board "
            "model if a board is given or connected, else for the baseline model (STEMlab 125-14).",
            {"type": "object", "properties": {
                "tool": {"type": "string", "enum": list(board_tools()) + [sp.name for sp in self.specs],
                         "description": "The board tool, or an rp_* tool made from one"},
                "board": {**BOARD_PROP, "description": BOARD_PROP["description"] + " (connected by rp_board_info)"},
                "action": {"type": "string", "description": "Only this action"},
            }, "required": ["tool"], "additionalProperties": False},
            self.help, output_schema=HELP_OUTPUT, annotations=RO, title="Help on a board tool")
        s.register_tool(
            "rp_board_read",
            "Read a board value with no change: " + "; ".join(f"{k}: {v[2]}" for k, v in READ_SOURCES.items()) + ".",
            {"type": "object", "properties": {
                "board": BOARD_PROP,
                "source": {"type": "string", "enum": list(READ_SOURCES), "description": "What to read"},
                "address": {"type": "integer", "minimum": 0, "maximum": 4294967295,
                            "description": "monitor_read: physical address, 4-byte aligned (1073741824 = 0x40000000)"},
                "count": {"type": "integer", "minimum": 1, "maximum": 1024, "default": 1,
                          "description": "monitor_read: 32-bit words, within the 4 KiB page"},
                "factory": {"type": "boolean", "default": False, "description": "calib_read: the factory zone"},
            }, "required": ["board", "source"], "additionalProperties": False},
            self.board_read, annotations=RO, title="Read a board value")
        s.register_tool(
            "rp_stream_client",
            "The streaming client packages the board offers (console and desktop, per platform, with the URL "
            "to download). The console client is rpsa_client: run 'rpsa_client --describe' for its options.",
            {"type": "object", "properties": {"board": BOARD_PROP}, "required": ["board"],
             "additionalProperties": False},
            self.stream_client, annotations=RO, title="Streaming clients")
        s.register_tool(
            "rp_stream_status",
            "State of the streaming server of the board: the service (present, active, enabled, start check) "
            "and its state file (/run/redpitaya/streaming/state.json). Read-only: it does not start or stop it.",
            {"type": "object", "properties": {"board": BOARD_PROP}, "required": ["board"],
             "additionalProperties": False},
            self.stream_status, annotations=RO, title="Streaming server state")
        s.register_tool(
            "rp_measure",
            "Measure the samples of a run on the host (BIN v1 or CSV file of rp_acq_capture or "
            "rp_measure_response): frequency, peak-to-peak, RMS, mean, duty, edges, period jitter, the delay "
            "between channels; the algorithms of the board tools (stats.h). Adds 'measure' to result.json.",
            {"type": "object", "properties": {
                "run_id": {"type": "string", "description": "The run (rp_runs)"},
                "channel": {"type": "string", "description": "Only this channel (1, 2, ...); all by default"},
                "metrics": {"type": "array", "items": {"type": "string", "enum": list(measure_mod.METRICS) + ["delay_s"]},
                            "description": "Only these metrics (all by default); delay_s: from the first channel"},
                "file": {"type": "string", "description": "A file of the run by name (the first BIN/CSV by default)"},
                "level_v": {"type": "number", "description": "Crossing level (the middle of min..max by default)"},
            }, "required": ["run_id"], "additionalProperties": False},
            self.measure, annotations=CONF, title="Measure a run")
        s.register_tool(
            "rp_compare",
            "Check a run against reference values: measured metrics (rp_measure) or fields of the tool result "
            "(e.g. inputs[0].gain), each with tol_abs or tol_rel. Writes the verdict (pass, fail, inconclusive "
            "with reasons) into result.json. A fail is a verdict, not a tool error.",
            {"type": "object", "properties": {
                "run_id": {"type": "string"},
                "reference": {"type": "array", "minItems": 1, "items": {
                    "type": "object", "properties": {
                        "metric": {"type": "string", "enum": list(measure_mod.METRICS) + ["delay_s"]},
                        "field": {"type": "string", "description": "Dotted path in the tool result: channels[0].rms_v"},
                        "channel": {"type": "string", "description": "metric: the channel (the first by default)"},
                        "value": {"type": "number"},
                        "tol_abs": {"type": "number", "minimum": 0},
                        "tol_rel": {"type": "number", "minimum": 0, "description": "0.01 = 1 %"},
                    }, "required": ["value"], "additionalProperties": False}},
            }, "required": ["run_id", "reference"], "additionalProperties": False},
            self.compare, annotations=CONF, title="Compare a run with a reference")
        if self.golden is not None:
            self._register_board_tools(lambda tool: self.golden.describe(tool, BASELINE_MODEL), "baseline")
        self.server.on_shutdown.append(self.leases.release_all)

    def _register_board_tools(self, describe_of, source: str) -> bool:
        """(Re)register the generated tools; True if anything changed."""
        changed = False
        with self._reg_lock:
            existing = {t.name: t for t in self.server.tools()}
            for spec in self.specs:
                d = describe_of(spec.tool)
                if d is None:
                    continue
                try:
                    gen = self._generate(spec, d, note=BASELINE_NOTE if source == "baseline" else None)
                except ValueError as exc:
                    log.warning("no %s: %s", spec.name, exc)
                    continue
                old = existing.get(spec.name)
                if old is not None and old.input_schema == gen.input_schema and old.description == gen.description:
                    continue
                self.server.register_tool(spec.name, gen.description, gen.input_schema, self._board_handler(spec),
                                          output_schema=gen.output_schema, annotations=gen.annotations)
                self._schema_source[spec.name] = source
                changed = True
        return changed

    def _generate(self, spec: BoardSpec, d: dict, note: str | None = None) -> GeneratedTool:
        actions = None
        gated = () if self.config.allow_fpga_load else spec.fpga_gated
        if spec.actions is not None:
            have = {a["name"] for a in d["actions"]}
            actions = [a for a in spec.actions if a in have and a not in gated]
        return build_tool(d, spec.name, actions=actions, allow_destructive=self.allow_destructive,
                          exclude_options=SERVER_EXCLUDED + spec.exclude + tuple(gated), renames=dict(spec.renames),
                          description=spec.description, note=note)

    # --- context tools -----------------------------------------------------------------------

    def discover(self, args: dict, ctx: CallContext) -> ToolResult:
        found = discover_mod.discover(self.transport, self.config, self.golden, ssh_config=self.ssh_config,
                                      probe_s=float(args.get("timeout_s", 3)), mdns=args.get("mdns"),
                                      broadcast=args.get("broadcast"), extra=args.get("boards"))
        ok = [b for b in found["boards"] if b["reachable"]]
        text = f"{len(ok)} board(s) answer of {len(found['boards'])} found: " + (
            ", ".join(f"{b['board']} ({b.get('model_name')})" for b in ok) or "none")
        if not found["boards"]:
            text = ("No boards found: add Host entries (rp*) to ~/.ssh/config or [boards.<name>] to "
                    "~/.config/rp-agent/config.toml, or give boards=[...]")
        return ToolResult(text, found, False)

    def _connect(self, alias: str, ctx: CallContext, refresh: bool = False) -> Board | ToolResult:
        try:
            check_board(alias)
            board = None if refresh else self.boards.get(alias)
            return board or self.boards.connect(alias, ctx.cancel, refresh=refresh)
        except BoardError as exc:
            return ToolResult(exc.outcome.text, exc.outcome.structured, True)
        except ValueError as exc:
            env = errors.server_error("rp_board_info", errors.E_PARAM, str(exc),
                                      "Give an ssh alias from ~/.ssh/config or user@host.")
            return ToolResult(errors.short_text(env), env, True)

    def board_info(self, args: dict, ctx: CallContext) -> ToolResult:
        try:
            check_board(args["board"])
            board = self.boards.connect(args["board"], ctx.cancel, refresh=bool(args.get("refresh")))
        except BoardError as exc:
            return ToolResult(exc.outcome.text, exc.outcome.structured, True)
        except ValueError as exc:
            env = errors.server_error("rp_board_info", errors.E_PARAM, str(exc),
                                      "Give an ssh alias from ~/.ssh/config or user@host.")
            return ToolResult(errors.short_text(env), env, True)
        info = board.summary()
        lease = self.leases.get(board.alias)
        info["lease"] = {"held": lease is not None, "until": lease.until if lease else None}
        avail = [t for t, v in info["tools"].items() if v["available"]]
        text = (f"{board.alias}: {board.model_name or board.model_enum}, ecosystem {board.ecosystem}, "
                f"{len(avail)}/{len(board_tools())} tools")
        if board.warnings:
            text += f", {len(board.warnings)} warning(s): " + "; ".join(board.warnings)
        if self._register_board_tools(board.describes.get, "board"):
            self.server.tools_changed()
        return ToolResult(text, info, False)

    def status(self, args: dict, ctx: CallContext) -> ToolResult:
        alias = args["board"]
        try:
            check_board(alias)
        except ValueError as exc:
            env = errors.server_error("rp_status", errors.E_PARAM, str(exc), "Give an ssh alias or user@host.")
            return ToolResult(errors.short_text(env), env, True)
        env = self.leases.env(alias)
        out: dict = {"board": alias}
        parts = (("profiles", ["--status"], "status"), ("rp-board-check", [], "board_check"), ("lease", [], "lease"))
        first_error = None
        for tool, targs, key in parts:
            res = self.transport.run(alias, tool, targs, env=env, timeout_s=15, cancel=ctx.cancel)
            o = errors.outcome(tool, res.exit_code, res.stdout, res.stderr, cancelled=res.cancelled,
                               timed_out=res.timed_out, mcp_tool="rp_status")
            if o.is_error:
                if o.structured["error"]["code"] in (errors.E_TRANSPORT, errors.E_INTERRUPTED) and first_error is None:
                    return ToolResult(o.text, o.structured, True)
                out[key] = {"error": o.structured["error"], "server": o.structured.get("server")}
            else:
                out[key] = o.structured.get("result")
        text_state = self.transport.read_text(alias, STREAMING_STATE)
        try:
            out["streaming"] = json.loads(text_state) if text_state else None
        except ValueError:
            out["streaming"] = {"unreadable": text_state[:200] if text_state else None}
        own = self.leases.get(alias)
        out["own_lease"] = {"held": own is not None, "until": own.until if own else None,
                            "remaining_s": round(own.until - time.time()) if own else None}
        hints = []
        st = out.get("status") or {}
        free = st.get("free") if isinstance(st, dict) else None
        if own is None:
            hints.append(f"no lease of this session: rp_lock board={alias} keeps other users off")
        if free is False:
            hints.append("the board is held: see status.holders")
        if out["streaming"]:
            hints.append("the streaming server has a state file: it may hold the ADC")
        out["hints"] = hints
        text = f"{alias}: {'free' if free else 'held' if free is False else 'unknown'}" + (
            f", own lease for {out['own_lease']['remaining_s']} s" if own else ", no own lease")
        return ToolResult(text + ("; " + "; ".join(hints) if hints else ""), out, False)

    def lock(self, args: dict, ctx: CallContext) -> ToolResult:
        alias = args["board"]
        try:
            check_board(alias)
        except ValueError as exc:
            env = errors.server_error("rp_lock", errors.E_PARAM, str(exc), "Give an ssh alias or user@host.")
            return ToolResult(errors.short_text(env), env, True)
        client = (self.server.client_info or {}).get("name") or "rp-agent-mcp"
        o = self.leases.take(alias, float(args.get("ttl_s", self.config.lease_ttl_s)),
                             args.get("purpose") or "rp-agent session", client=f"rp-agent-mcp/{client}",
                             cancel=ctx.cancel)
        if not o.is_error:
            lease = self.leases.get(alias)
            o.text = f"{alias} leased until {time.strftime('%H:%M:%S', time.localtime(lease.until))}" if lease else o.text
        return ToolResult(o.text, o.structured, o.is_error)

    def release(self, args: dict, ctx: CallContext) -> ToolResult:
        alias = args["board"]
        try:
            check_board(alias)
        except ValueError as exc:
            env = errors.server_error("rp_release", errors.E_PARAM, str(exc), "Give an ssh alias or user@host.")
            return ToolResult(errors.short_text(env), env, True)
        o = self.leases.release(alias, ctx.cancel)
        return ToolResult(o.text, o.structured, o.is_error)

    def list_runs(self, args: dict, ctx: CallContext) -> ToolResult:
        if self.runs is None:
            env = errors.server_error("rp_runs", errors.E_UNSUPPORTED, "No runs directory", "Start with --runs-dir.")
            return ToolResult(errors.short_text(env), env, True)
        if args.get("id"):
            doc = self.runs.get(args["id"])
            if doc is None:
                env = errors.server_error("rp_runs", errors.E_PARAM, f"no run {args['id']}", "See rp_runs without id.")
                return ToolResult(errors.short_text(env), env, True)
            return ToolResult(f"run {args['id']}", doc, False)
        items = self.runs.list(int(args.get("limit", 20)), args.get("board"), args.get("tool"))
        return ToolResult(f"{len(items)} run(s) in {self.runs.root}", {"runs": items, "dir": str(self.runs.root)}, False)

    # --- hand-made read-only board tools ------------------------------------------------------

    def _bad_board(self, name: str, alias: str) -> ToolResult | None:
        try:
            check_board(alias)
        except ValueError as exc:
            env = errors.server_error(name, errors.E_PARAM, str(exc), "Give an ssh alias or user@host.")
            return ToolResult(errors.short_text(env), env, True)
        return None

    def board_read(self, args: dict, ctx: CallContext) -> ToolResult:
        alias, source = args["board"], args["source"]
        tool, action, _ = READ_SOURCES[source]
        board = self._connect(alias, ctx)
        if isinstance(board, ToolResult):
            return board
        d = board.describes.get(tool)
        act = next((a for a in d["actions"] if a["name"] == action), None) if d else None
        if d is None or (action is not None and (act is None or act["kind"] != "read")):
            env = errors.server_error("rp_board_read", errors.E_UNSUPPORTED,
                                      f"{tool} on {alias} can not read {source}: "
                                      f"{board.missing.get(tool, 'no such action') if d is None else 'no such action'}",
                                      "Update the ecosystem of the board.")
            return ToolResult(errors.short_text(env), env, True)
        argv = [max(act["forms"], key=len)] if act is not None else []
        if source == "monitor_read":
            if "address" not in args:
                env = errors.server_error("rp_board_read", errors.E_PARAM, "monitor_read needs address",
                                          "Give address (and count).")
                return ToolResult(errors.short_text(env), env, True)
            addr, count = int(args["address"]), int(args.get("count", 1))
            if addr % 4:
                env = errors.server_error("rp_board_read", errors.E_PARAM, f"address {addr:#x} is not 4-byte aligned",
                                          "Give an address that is a multiple of 4.", {"option": "address"})
                return ToolResult(errors.short_text(env), env, True)
            argv += [f"{addr:#x}", str(count)]
        elif source == "calib_read" and args.get("factory"):
            argv = ["--factory"]
        res = self.transport.run(alias, tool, argv, env=self.leases.env(alias), timeout_s=20, cancel=ctx.cancel)
        o = errors.outcome(tool, res.exit_code, res.stdout, res.stderr, cancelled=res.cancelled,
                           timed_out=res.timed_out, mcp_tool="rp_board_read")
        return ToolResult(o.text, o.structured, o.is_error)

    def stream_client(self, args: dict, ctx: CallContext) -> ToolResult:
        alias = args["board"]
        bad = self._bad_board("rp_stream_client", alias)
        if bad is not None:
            return bad
        status, body = self.transport.http_get(alias, HTTP_PATHS[0], timeout_s=6)
        problem = self._http_problem("rp_stream_client", alias, status, body)
        if problem is not None:
            return problem
        try:
            packages = json.loads(body)
            if not isinstance(packages, list):
                raise ValueError("not a list")
        except ValueError:
            env = errors.server_error("rp_stream_client", errors.E_UNSUPPORTED,
                                      "the board gives the client list only as names (older ecosystem)",
                                      "Update the ecosystem of the board, or download the client from its web page.",
                                      {"body": body[:500]})
            return ToolResult(errors.short_text(env), env, True)
        out = {"board": alias, "packages": packages,
               "note": "Download the package for the host platform from its url (http://<board><url>). The console "
                       "client rpsa_client tells its options with 'rpsa_client --describe' (rp-cli-describe/1)."}
        names = ", ".join(f"{p.get('kind')}/{p.get('platform')}" for p in packages if isinstance(p, dict))
        return ToolResult(f"{alias}: {len(packages)} client package(s): {names or 'none'}", out, False)

    def stream_status(self, args: dict, ctx: CallContext) -> ToolResult:
        alias = args["board"]
        bad = self._bad_board("rp_stream_status", alias)
        if bad is not None:
            return bad
        text_state = self.transport.read_text(alias, STREAMING_STATE)
        try:
            state = json.loads(text_state) if text_state else None
        except ValueError:
            state = {"unreadable": text_state[:200]}
        status, body = self.transport.http_get(alias, HTTP_PATHS[1], timeout_s=6)
        service = None
        service_error = None
        if status == 200:
            try:
                service = json.loads(body)
            except ValueError:
                service_error = "the service page did not give JSON"
        else:
            service_error = f"GET {HTTP_PATHS[1]}: " + (f"HTTP {status}" if status else (body or "no answer"))
        if service is None and state is None and status is None:
            env = errors.server_error("rp_stream_status", errors.E_TRANSPORT, f"{alias}: {service_error}",
                                      "Check that the board answers (rp_board_info).")
            return ToolResult(errors.short_text(env), env, True)
        out = {"board": alias, "service": service, "state": state}
        if service_error:
            out["service_error"] = service_error
        active = (service or {}).get("active") if isinstance(service, dict) else None
        text = f"{alias}: streaming service {active or 'unknown'}" + (
            f", state file: {', '.join(sorted(state))[:200]}" if isinstance(state, dict) else ", no state file")
        return ToolResult(text, out, False)

    # --- host tools on runs -------------------------------------------------------------------

    def _err(self, name: str, code: int, message: str, remedy: str, details: dict | None = None) -> ToolResult:
        env = errors.server_error(name, code, message, remedy, details)
        return ToolResult(errors.short_text(env), env, True)

    def _load_run(self, name: str, rid: str) -> tuple[Run, dict] | ToolResult:
        if self.runs is None:
            return self._err(name, errors.E_UNSUPPORTED, "No runs directory", "Start with --runs-dir.")
        doc = self.runs.get(rid)
        if doc is None:
            return self._err(name, errors.E_PARAM, f"no run {rid}", "See rp_runs.")
        return Run(rid, self.runs.root / rid), doc

    def _measure_doc(self, name: str, run: Run, doc: dict, args: dict) -> dict | ToolResult:
        files = [f for f in doc.get("files") or [] if f.get("verified")]
        want = args.get("file")
        if want is not None:
            files = [f for f in files if f.get("name") == want]
        else:
            files = [f for f in files if str(f.get("name", "")).rsplit(".", 1)[-1] in ("bin", "csv")]
        if not files:
            return self._err(name, errors.E_PARAM, f"run {run.id} has no {want or 'BIN/CSV'} data file",
                             "Capture with rp_acq_capture or rp_measure_response first; see rp_runs id=<run>.")
        f = files[0]
        try:
            data = binfile.read(run.dir / f["name"])
        except binfile.FileFormatError as exc:
            return self._err(name, errors.E_UNSUPPORTED, f"{f['name']}: {exc}", "Measure a BIN or CSV file.")
        except OSError as exc:
            return self._err(name, errors.E_IO, f"{f['name']}: {exc}", "Check the runs directory.")
        chans = data.channels
        if args.get("channel") is not None:
            c = data.channel(args["channel"])
            if c is None:
                return self._err(name, errors.E_PARAM, f"no channel {args['channel']} in {f['name']}",
                                 "Use one of: " + ", ".join(str(c.id) for c in data.channels))
            chans = [c]
        metrics = args.get("metrics")
        rows, rises = [], {}
        for c in chans:
            summ = measure_mod.summarize(c.values, data.rate_hz, level=args.get("level_v"))
            rises[c.id] = summ.get("_rises") or []
            row = {"channel": c.id, "unit": c.unit, **measure_mod.public(summ)}
            if metrics:
                row = {k: v for k, v in row.items() if k in ("channel", "unit") or k in metrics
                       or (k == "preview" and "preview" in metrics)}
            rows.append(row)
        delays = []
        if len(chans) > 1 and (not metrics or "delay_s" in metrics):
            ref = chans[0].id
            for c in chans[1:]:
                delays.append({"from": ref, "to": c.id, "delay_s": measure_mod.delay_s(rises[ref], rises[c.id],
                                                                                        data.rate_hz)})
        return {"file": f["name"], "format": data.format, "rate_hz": data.rate_hz, "lost_samples": data.lost_samples,
                "level_v": args.get("level_v"), "channels": rows, "delays": delays,
                "time": time.strftime("%Y-%m-%dT%H:%M:%S%z")}

    def measure(self, args: dict, ctx: CallContext) -> ToolResult:
        loaded = self._load_run("rp_measure", args["run_id"])
        if isinstance(loaded, ToolResult):
            return loaded
        run, doc = loaded
        m = self._measure_doc("rp_measure", run, doc, args)
        if isinstance(m, ToolResult):
            return m
        with self._run_lock:
            doc = self.runs.get(run.id) or doc
            doc["measure"] = m
            self.runs.write_result(run, doc)
        parts = []
        for r in m["channels"]:
            f = r.get("frequency_hz")
            pp = r.get("peak_to_peak_v")
            parts.append(f"ch{r['channel']}: " + ", ".join(x for x in (
                f"{f:.6g} Hz" if isinstance(f, (int, float)) else None,
                f"{pp:.4g} Vpp" if isinstance(pp, (int, float)) else None) if x) or f"ch{r['channel']}")
        for d in m["delays"]:
            if d["delay_s"] is not None:
                parts.append(f"delay ch{d['from']}->ch{d['to']} {d['delay_s']:.4g} s")
        return ToolResult(f"run {run.id} ({m['file']}): " + "; ".join(parts), {"run_id": run.id, **m}, False)

    def compare(self, args: dict, ctx: CallContext) -> ToolResult:
        loaded = self._load_run("rp_compare", args["run_id"])
        if isinstance(loaded, ToolResult):
            return loaded
        run, doc = loaded
        for i, ref in enumerate(args["reference"]):
            if ("metric" in ref) == ("field" in ref):
                return self._err("rp_compare", errors.E_PARAM, f"reference[{i}]: give metric or field (one of them)",
                                 "metric: measured on the samples; field: a path in the tool result.")
            if ref.get("tol_abs") is None and ref.get("tol_rel") is None:
                return self._err("rp_compare", errors.E_PARAM, f"reference[{i}]: give tol_abs or tol_rel",
                                 "A check needs a tolerance.")
        need_measure = any("metric" in r for r in args["reference"])
        m = None
        if need_measure:  # measured again: a stored rp_measure may be of one channel, some metrics, a level
            m = self._measure_doc("rp_compare", run, doc, {})
            if isinstance(m, ToolResult):
                return m
        result = (doc.get("envelope") or {}).get("result")
        items = []
        for ref in args["reference"]:
            tol_abs, tol_rel = ref.get("tol_abs"), ref.get("tol_rel")
            if "field" in ref:
                try:
                    value = measure_mod.lookup(result, ref["field"])
                except KeyError:
                    items.append({"check": ref["field"], "measured": None, "expected": ref["value"],
                                  "result": "inconclusive", "reason": f"{ref['field']}: no such field in the result"})
                    continue
                items.append(measure_mod.check(ref["field"], value, ref["value"], tol_abs, tol_rel))
                continue
            metric, ch = ref["metric"], ref.get("channel")
            rows = m["channels"]
            row = next((r for r in rows if ch is None or str(r["channel"]) == str(ch)), None)
            label = f"ch{row['channel']}.{metric}" if row else f"ch{ch}.{metric}"
            if metric == "delay_s":
                d = next((d for d in m["delays"] if ch is None or str(d["to"]) == str(ch)), None)
                value = d["delay_s"] if d else None
                label = f"delay ch{d['from']}->ch{d['to']}" if d else "delay"
            else:
                value = row.get(metric) if row else None
            items.append(measure_mod.check(label, value, ref["value"], tol_abs, tol_rel))
        v = measure_mod.verdict(items)
        v["reference"] = args["reference"]
        v["time"] = time.strftime("%Y-%m-%dT%H:%M:%S%z")
        with self._run_lock:
            doc = self.runs.get(run.id) or doc
            if m is not None and "measure" not in doc:
                doc["measure"] = m
            doc["verdict"] = v
            self.runs.write_result(run, doc)
        return ToolResult(f"run {run.id}: {v['verdict']}: " + "; ".join(v["reasons"]), {"run_id": run.id, **v}, False)

    def _http_problem(self, name: str, alias: str, status: int | None, body: str) -> ToolResult | None:
        if status == 200:
            return None
        if status is None:
            env = errors.server_error(name, errors.E_TRANSPORT, f"{alias}: {body or 'no answer'}",
                                      "Check that the board answers (rp_board_info).")
        elif status in (401, 403) or 300 <= status < 400:
            env = errors.server_error(name, errors.E_UNSUPPORTED, f"{alias}: the web login refuses the request "
                                      f"(HTTP {status})", "Turn the web login off on the board or use its web page.",
                                      {"http_status": status})
        else:
            env = errors.server_error(name, errors.E_UNSUPPORTED, f"{alias}: HTTP {status}",
                                      "Update the ecosystem of the board (the streaming application).",
                                      {"http_status": status})
        return ToolResult(errors.short_text(env), env, True)

    # --- generated board tools ---------------------------------------------------------------

    def _board_handler(self, spec: BoardSpec):
        def handler(args: dict, ctx: CallContext) -> ToolResult:
            return self.call_board_tool(spec, args, ctx)
        return handler

    def call_board_tool(self, spec: BoardSpec, args: dict, ctx: CallContext) -> ToolResult:
        alias = args.get("board")
        board = self._connect(alias, ctx)
        if isinstance(board, ToolResult):
            return board
        d = board.describes.get(spec.tool)
        if d is None:
            env = errors.server_error(spec.name, errors.E_UNSUPPORTED,
                                      f"{spec.tool} on {alias}: {board.missing.get(spec.tool, 'not on the board')}",
                                      "Update the ecosystem of the board.")
            return ToolResult(errors.short_text(env), env, True)
        gen = self._generate(spec, d)
        args = coerce(args, gen.input_schema)
        problems = validate(args, gen.input_schema)
        if problems:
            code = errors.E_RANGE if any("minimum" in p or "maximum" in p for p in problems) else errors.E_PARAM
            env = errors.server_error(spec.name, code, f"Wrong arguments for {board.model_name}: " + "; ".join(problems),
                                      f"See rp_help tool={spec.name} board={alias}.", {"problems": problems})
            return ToolResult(errors.short_text(env), env, True)
        try:
            action, argv = gen.argv(args)
        except ArgumentError as exc:
            env = errors.server_error(spec.name, errors.E_PARAM, str(exc), f"See rp_help tool={spec.name}.")
            return ToolResult(errors.short_text(env), env, True)
        kind = next((a["kind"] for a in gen.actions if a["name"] == action), "configure")
        if spec.limits and action in (None, "set"):
            bad = self._check_limits(board, args, spec.name, spec.amp_peak,
                                     dict(spec.renames).get("amplitude", "amplitude"))
            if bad is not None:
                return bad
        if self.config.require_lease and kind != "read" and not self.leases.holds(alias):
            env = errors.server_error(spec.name, errors.E_BUSY, f"{alias} is not leased by this session",
                                      f"Call rp_lock board={alias} first (require_lease is on).",
                                      {"holder": "lease"}, {"retryable": False})
            return ToolResult(errors.short_text(env), env, True)
        self.leases.maybe_renew(alias)
        env = self.leases.env(alias)
        if spec.fpga_gated and (action in spec.fpga_gated or any(args.get(o) for o in spec.fpga_gated)):
            bad = self._board_check(alias, spec.name, env, ctx)
            if bad is not None:
                return bad

        makes_run = spec.run and self.runs is not None and (spec.run_actions is None or action in spec.run_actions)
        run = self.runs.create(alias, spec.name) if makes_run else None
        if run is not None and spec.files:
            fmt = args.get("format") or spec.default_format
            ext = "bin" if fmt == "bin_freq" else fmt
            argv += [f"--out={remote_run_dir(run.id)}/{spec.file_stem}.{ext}", "--sha256"]
        timeout = self._host_timeout(d, args)
        res = self.transport.run(alias, spec.tool, argv, env=env, timeout_s=timeout, cancel=ctx.cancel,
                                 run_id=run.id if (run is not None and spec.files) else None)
        o = errors.outcome(spec.tool, res.exit_code, res.stdout, res.stderr, cancelled=res.cancelled,
                           timed_out=res.timed_out, mcp_tool=spec.name)
        structured, text, is_error = o.structured, o.text, o.is_error
        if run is not None:
            files = []
            if spec.files:
                files = self._collect_files(alias, run, structured)
                self.transport.remove_run_dir(alias, run.id)
            bad = [f for f in files if not f["verified"]]
            if bad:
                is_error = True
                structured.setdefault("server", {})["hint"] = "a data file did not arrive intact: run it again"
                text += f" Copy check failed: {', '.join(f['name'] for f in bad)}."
            self.runs.write_result(run, self._run_doc(run.id, board, spec, action, argv, args, structured, files,
                                                      res.stderr))
            structured["run"] = {"id": run.id, "dir": str(run.dir), "files": files}
            text += f" Run {run.id}" + (f": {len(files)} file(s) in {run.dir}" if files else "") + "."
        return ToolResult(text, structured, is_error)

    def _board_check(self, alias: str, name: str, env: dict, ctx: CallContext) -> ToolResult | None:
        """rp-board-check before an FPGA load (RG 3.2): refuse while anything holds the board."""
        res = self.transport.run(alias, "rp-board-check", [], env=env, timeout_s=20, cancel=ctx.cancel)
        o = errors.outcome("rp-board-check", res.exit_code, res.stdout, res.stderr, cancelled=res.cancelled,
                           timed_out=res.timed_out, mcp_tool=name)
        if o.is_error:
            return ToolResult(o.text, o.structured, True)
        result = o.structured.get("result") or {}
        if result.get("free") is False:
            holders = result.get("holders") or []
            who = "; ".join(str(h.get("message")) for h in holders if isinstance(h, dict)) or "something"
            env_ = errors.server_error(name, errors.E_BUSY, f"{alias} is held ({who}): the FPGA image is not loaded",
                                       "Free the board (see rp_status) and call again.",
                                       {"holder": "board_check", "holders": holders}, {"retryable": True})
            return ToolResult(errors.short_text(env_), env_, True)
        return None

    def _check_limits(self, board: Board, args: dict, name: str, amp_peak: bool = False,
                      amp_prop: str = "amplitude") -> ToolResult | None:
        if amp_prop not in args and "offset" not in args:
            return None
        facts = board.facts or {}
        fs = facts.get("dac_out_full_scale_v") or []
        ch = args.get("channel", "1")
        chans = range(1, len(fs) + 1) if ch == "all" else [int(ch)] if str(ch).isdigit() else []
        limits = [float(fs[c - 1]) for c in chans if 0 < c <= len(fs)]
        amp_limit = min(limits) if limits else None
        off_limit = amp_limit
        bc = self.config.board(board.alias)
        for value, attr in ((self.config.amplitude_v, "amp"), (bc.amplitude_v if bc else None, "amp"),
                            (self.config.offset_v, "off"), (bc.offset_v if bc else None, "off")):
            if value is None:
                continue
            if attr == "amp":
                amp_limit = value if amp_limit is None else min(amp_limit, value)
            else:
                off_limit = value if off_limit is None else min(off_limit, value)
        vpp = float(args.get(amp_prop, 0) or 0)
        off = float(args.get("offset", 0) or 0)
        peak = (vpp if amp_peak else vpp / 2) + abs(off)
        problem = None
        if off_limit is not None and abs(off) > off_limit + 1e-12:
            problem = (f"|offset| {abs(off):g} V is above the limit {off_limit:g} V", {"limit_v": off_limit, "option": "offset"})
        elif amp_limit is not None and peak > amp_limit + 1e-12:
            problem = (f"{amp_prop if amp_peak else amp_prop + '/2'} + |offset| = {peak:g} V is above the limit {amp_limit:g} V",
                       {"limit_v": amp_limit, "peak_v": peak, "option": amp_prop})
        if problem is None:
            return None
        env = errors.server_error(name, errors.E_RANGE, problem[0],
                                  "Lower the amplitude or the offset; the limit is the output full scale of the "
                                  "model or [limits]/[boards.<name>] of the server config.",
                                  dict(problem[1], source="server_limit",
                                       range={"min": 0, "max": problem[1]["limit_v"]}))
        return ToolResult(errors.short_text(env), env, True)

    def _host_timeout(self, d: dict, args: dict) -> float:
        opt = next((o for o in d["options"] if o["name"] == "timeout"), None)
        if opt is None:
            return 60.0 + 10.0
        value = args.get("timeout", opt["default"])
        if value is None:
            value = 30.0
        if isinstance(value, (int, float)) and value < 0:
            return INFINITE_S
        try:
            base = float(value)
        except (TypeError, ValueError):
            base = 30.0
        extra = 0.0
        if args.get("action") == "series":
            extra = float(args.get("count", 10)) * (base + float(args.get("interval", 0) or 0))
        return base + extra + 10.0

    def _collect_files(self, alias: str, run, structured: dict) -> list[dict]:
        listed = ((structured.get("result") or {}).get("files")) or []
        files = []
        for f in listed:
            path = f.get("path") if isinstance(f, dict) else None
            if not isinstance(path, str) or not inside_run_dir(path, run.id):
                log.warning("file %r is outside the run directory: not copied", path)
                continue
            name = posixpath.basename(path)
            local = run.dir / name
            err = self.transport.fetch(alias, path, local)
            item = {"name": name, "remote_path": path, "path": str(local), "format": f.get("format"),
                    "size": None, "sha256": None, "verified": False}
            if err:
                item["error"] = err
            else:
                data = local.read_bytes()
                item["size"] = len(data)
                item["sha256"] = hashlib.sha256(data).hexdigest()
                ok_size = f.get("size_bytes") in (None, len(data))
                ok_hash = f.get("sha256") in (None, item["sha256"])
                item["verified"] = bool(ok_size and ok_hash and f.get("sha256"))
                if not (ok_size and ok_hash):
                    item["error"] = "size or sha256 differ from what the board wrote"
            files.append(item)
        return files

    def _run_doc(self, rid: str, board: Board, spec: BoardSpec, action, argv, args, envelope, files, stderr) -> dict:
        lease = self.leases.get(board.alias)
        prof = board.profiles or {}
        return {
            "id": rid, "created": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
            "board": {"alias": board.alias, "model_enum": board.model_enum, "model_id": board.model_id,
                      "os": board.os, "ecosystem": board.ecosystem,
                      "fpga": (prof.get("fpga") or {}).get("version"), "calibration_source": board.calibration_source},
            "tool": spec.tool, "mcp_tool": spec.name, "action": action,
            "argv": [spec.tool, "--json", *argv], "command": shlex.join([spec.tool, "--json", *argv]),
            "mcp_args": args, "lease_owner": lease.owner if lease else None,
            "envelope": {k: v for k, v in envelope.items() if k != "run"}, "files": files,
            "verdict": {"verdict": "inconclusive", "reasons": ["no reference: rp_compare sets the verdict"]},
            "stderr": stderr,
        }

    # --- help --------------------------------------------------------------------------------

    def help(self, args: dict, ctx: CallContext) -> ToolResult:
        tool = args["tool"]
        spec = self.spec_by_name.get(tool)
        board_tool = spec.tool if spec else tool
        alias = args.get("board")
        board = self.boards.get(alias) if alias else None
        if alias and board is None:
            env = errors.server_error("rp_help", errors.E_PARAM, f"board {alias} is not connected",
                                      f"Call rp_board_info board={alias} first.")
            return ToolResult(errors.short_text(env), env, True)
        if board is None and not alias:
            connected = self.boards.all()
            board = connected[0] if len(connected) == 1 else None

        note = ""
        if board is not None:
            d = board.describes.get(board_tool)
            source = "board"
            if d is None:
                reason = board.missing.get(board_tool, "not on the board")
                env = errors.server_error("rp_help", errors.E_UNSUPPORTED, f"{board_tool} on {board.alias}: {reason}",
                                          "Update the ecosystem of the board.")
                return ToolResult(errors.short_text(env), env, True)
        else:
            d = self.golden.describe(board_tool, BASELINE_MODEL) if self.golden else None
            source = "baseline"
            note = "Ranges are of the baseline model; call rp_board_info for the ranges of a board."
            if d is None:
                env = errors.server_error("rp_help", errors.E_UNSUPPORTED, f"no description of {board_tool} without a board",
                                          "Call rp_board_info for a board first.")
                return ToolResult(errors.short_text(env), env, True)

        actions = [a for a in d["actions"] if self.allow_destructive or a["kind"] != "destructive"]
        gated = () if (spec is None or self.config.allow_fpga_load) else spec.fpga_gated
        if spec is not None and spec.actions is not None:
            actions = [a for a in actions if a["name"] in spec.actions and a["name"] not in gated]
        only = args.get("action")
        if only is not None:
            if only not in [a["name"] for a in actions]:
                env = errors.server_error("rp_help", errors.E_PARAM, f"{board_tool} has no action {only!r} here",
                                          "Use one of: " + ", ".join(a["name"] for a in actions))
                return ToolResult(errors.short_text(env), env, True)
            actions = [a for a in actions if a["name"] == only]
        gen = build_tool(d, spec.name if spec else None,
                         actions=[a["name"] for a in actions] if d["actions"] else None,
                         allow_destructive=self.allow_destructive,
                         exclude_options=(SERVER_EXCLUDED + spec.exclude + tuple(gated)) if spec else (),
                         renames=dict(spec.renames) if spec else None)
        hidden_forms = self._hidden_forms(d)
        examples = [e for e in d["examples"] if not (_forms_in(e["args"]) & hidden_forms)]

        out = {
            "tool": tool, "source": source, "model": d.get("model"),
            "summary": d["summary"], "description": d.get("description"),
            "actions": [{"name": a["name"], "kind": a["kind"], "default": a["default"], "help": a["help"]}
                        for a in actions],
            "examples": [{"args": e["args"], "help": e["help"]} for e in examples],
            "exit_codes": d["exit_codes"],
            "input_schema": gen.input_schema,
        }
        if note:
            out["note"] = note
        model = (d.get("model") or {}).get("name") or "any model"
        text = f"{tool} ({model}, {source}): {d['summary']} Actions: {', '.join(a['name'] for a in actions) or '-'}."
        return ToolResult(text, out, False)

    def _hidden_forms(self, d: dict) -> set[str]:
        if self.allow_destructive:
            return set()
        forms: set[str] = set()
        for a in d["actions"]:
            if a["kind"] == "destructive":
                forms.update(a["forms"])
        for o in d["options"]:
            if o["kind"] == "destructive":
                forms.update(o["forms"])
        return forms


def _forms_in(args: str) -> set[str]:
    try:
        words = shlex.split(args)
    except ValueError:
        words = args.split()
    return {w.split("=", 1)[0] for w in words if w.startswith("-")}


BOARD_INFO_OUTPUT = {
    "type": "object",
    "properties": {
        "board": {"type": "string"},
        "model": {"type": "object", "description": "id, enum, name of the board model"},
        "ecosystem": {"type": ["string", "null"], "description": "Version (and build) of /opt/redpitaya/version.txt"},
        "os": {"type": ["string", "null"], "description": "OS version (monitor --versions)"},
        "calibration_source": {"type": ["string", "null"], "description": "Calibration in use (calib: source)"},
        "facts": {"type": ["object", "null"], "description": "The model facts (board_models.json)"},
        "profiles": {"type": "object", "description": "The result of profiles --json"},
        "status": {"type": ["object", "null"], "description": "The result of profiles --status --json"},
        "tools": {"type": "object", "description": "Per board tool: available, version, actions or reason"},
        "describe_cache": {"type": "string", "enum": ["hit", "miss", "off"]},
        "lease": {"type": "object", "description": "The lease of this session: held, until"},
        "warnings": {"type": "array"},
    },
    "required": ["board", "model", "tools"],
}

HELP_OUTPUT = {
    "type": "object",
    "properties": {
        "tool": {"type": "string"},
        "source": {"type": "string", "description": "board: from the board; baseline: golden files of the baseline model"},
        "model": {"type": ["object", "null"]},
        "summary": {"type": "string"},
        "description": {"type": ["string", "null"]},
        "actions": {"type": "array"},
        "examples": {"type": "array"},
        "exit_codes": {"type": "array"},
        "input_schema": {"type": "object", "description": "Flat schema of the options (what an rp_* tool takes)"},
        "note": {"type": "string"},
    },
    "required": ["tool", "source"],
}
