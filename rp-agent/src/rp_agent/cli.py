"""rp-agent-mcp: the MCP server on stdio.

    rp-agent-mcp                          boards over ssh (aliases of ~/.ssh/config)
    rp-agent-mcp --mock STEM_125_14_v1_1  a board made of golden files, any board name
    rp-agent-mcp setup <board-or-ip>      one-time key login setup for a board (onboard.py)
"""

from __future__ import annotations

import argparse
import io
import logging
import os
import signal
import sys
from pathlib import Path

from rp_agent import __version__
from rp_agent.core import config as config_mod
from rp_agent.core import extensions as extensions_mod
from rp_agent.core import golden as golden_mod
from rp_agent.core.runs import RunStore
from rp_agent.drivers.board import Boards, DescribeCache, default_cache_dir
from rp_agent.drivers.lease import LeaseManager
from rp_agent.drivers.ssh import SshTransport
from rp_agent.drivers.transport import AliasTransport
from rp_agent.drivers.tools import Tools, apply_extensions
from rp_agent.mcp.jsonrpc import StdioChannel
from rp_agent.mcp.server import Server

log = logging.getLogger("rp_agent")


def default_log_file() -> Path:
    base = os.environ.get("XDG_STATE_HOME") or os.path.join(os.path.expanduser("~"), ".local", "state")
    return Path(base) / "rp-agent" / "log"


def parse_args(argv: list[str] | None) -> argparse.Namespace:
    p = argparse.ArgumentParser(prog="rp-agent-mcp", description="MCP server (stdio) for Red Pitaya boards")
    p.add_argument("--version", action="version", version=f"%(prog)s {__version__}")
    p.add_argument("--mock", metavar="MODEL", help="serve a mock board of this model (golden files), no ssh")
    p.add_argument("--mock-scenario", metavar="TOOL=SCENARIO", action="append", default=[],
                   help="mock errors per board tool: busy, timeout, hw, no_envelope, ssh255, missing, slow")
    p.add_argument("--golden-dir", type=Path, help="the golden --describe files (tools/golden/describe)")
    p.add_argument("--cache-dir", type=Path, help="describe cache (default ~/.cache/rp-agent/describe)")
    p.add_argument("--no-cache", action="store_true", help="do not keep --describe on disk")
    p.add_argument("--ssh", default="ssh", help="the ssh program")
    p.add_argument("--no-multiplex", action="store_true", help="no ssh ControlMaster")
    p.add_argument("--allow-destructive", action="store_true", default=None,
                   help="offer destructive actions and options (EEPROM writes ...); off by default")
    p.add_argument("--allow-fpga-load", action="store_true", default=None,
                   help="let rp_la_capture load the logic analyzer image (load_fpga, restore_fpga); off by default")
    p.add_argument("--require-lease", action="store_true", default=None,
                   help="configure actions only under a lease of this session (rp_lock)")
    p.add_argument("--extension", type=Path, action="append", default=[], metavar="FILE",
                   help="an extension (rp-agent-extension/1 JSON): more board tools and MCP tools; repeatable, "
                        "added to extensions of the config")
    p.add_argument("--config", type=Path, help="server config (default ~/.config/rp-agent/config.toml)")
    p.add_argument("--runs-dir", type=Path, help="runs (default ~/.local/share/rp-agent/runs)")
    p.add_argument("--lease-dir", type=Path, help="lease tokens, 0600 (default ~/.cache/rp-agent/lease)")
    p.add_argument("--ssh-config", type=Path, help="ssh config read by rp_discover (default ~/.ssh/config)")
    p.add_argument("--log-level", default="INFO", choices=["DEBUG", "INFO", "WARNING", "ERROR"])
    p.add_argument("--log-file", default=None,
                   help="log file besides stderr (default ~/.local/state/rp-agent/log; '' for none)")
    return p.parse_args(argv)


def setup_logging(level: str, log_file: str | None) -> None:
    root = logging.getLogger("rp_agent")
    root.setLevel(level)
    root.propagate = False
    fmt = logging.Formatter("%(asctime)s %(levelname)s %(name)s: %(message)s")
    err = logging.StreamHandler(sys.stderr)
    err.setFormatter(fmt)
    root.addHandler(err)
    path = default_log_file() if log_file is None else (Path(log_file) if log_file else None)
    if path is not None:
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            fh = logging.FileHandler(path, encoding="utf-8")
            fh.setFormatter(fmt)
            root.addHandler(fh)
        except OSError as exc:
            root.warning("no log file %s: %s", path, exc)


def build(args: argparse.Namespace) -> tuple[Server, object]:
    try:
        config = config_mod.load(args.config)
    except (OSError, ValueError) as exc:
        raise SystemExit(f"config: {exc}")
    if args.allow_destructive:
        config.allow_destructive = True
    if args.allow_fpga_load:
        config.allow_fpga_load = True
    if args.require_lease:
        config.require_lease = True
    if args.runs_dir:
        config.runs_dir = args.runs_dir
    golden = golden_mod.load(args.golden_dir)
    try:
        exts = [extensions_mod.load(p) for p in [*config.extensions, *args.extension]]
        extra_specs = apply_extensions(exts, golden)
    except extensions_mod.ExtensionError as exc:
        raise SystemExit(f"extension: {exc}")
    if args.mock:
        from rp_agent.mock.transport import MockTransport
        if golden is None:
            raise SystemExit("--mock needs the golden files: --golden-dir or RP_AGENT_GOLDEN_DIR")
        scenarios = {}
        for item in args.mock_scenario:
            tool, sep, sc = item.partition("=")
            if not sep:
                raise SystemExit(f"--mock-scenario {item!r}: expected TOOL=SCENARIO")
            scenarios[tool] = sc
        try:
            transport = MockTransport(golden, args.mock, scenarios)
        except ValueError as exc:
            raise SystemExit(str(exc))
        # A mock gives the same answers every time: no disk cache unless asked for.
        cache_root = args.cache_dir
    else:
        transport = SshTransport(args.ssh, multiplex=False if args.no_multiplex else None)
        cache_root = args.cache_dir or default_cache_dir()
    if args.no_cache:
        cache_root = None
    hosts = {alias: b.host for alias, b in config.boards.items() if b.host}
    if hosts:
        transport = AliasTransport(transport, hosts)
    if golden is None:
        log.warning("no golden files: model facts and the baseline help are not available")

    server = Server()
    boards = Boards(transport, golden, DescribeCache(cache_root))
    # A mock board forgets its lease at exit: keep no token files for it unless asked.
    lease_dir = args.lease_dir if args.mock else (args.lease_dir or config_mod.cache_root() / "lease")
    leases = LeaseManager(transport, lease_dir)
    runs = RunStore(config.runs_dir, config.max_runs, config.max_bytes)
    Tools(server, boards, golden, config=config, leases=leases, runs=runs, ssh_config=args.ssh_config,
          extra_specs=extra_specs).register()
    server.on_shutdown.append(transport.close)
    return server, transport


def main(argv: list[str] | None = None) -> int:
    raw = sys.argv[1:] if argv is None else argv
    if raw[:1] == ["setup"]:
        from rp_agent import onboard
        return onboard.main(raw[1:])
    args = parse_args(argv)
    setup_logging(args.log_level, args.log_file)
    server, _ = build(args)
    log.info("rp-agent-mcp %s on stdio%s", __version__, f" (mock {args.mock})" if args.mock else "")

    def on_term(signum, frame):  # noqa: ARG001
        raise KeyboardInterrupt

    signal.signal(signal.SIGTERM, on_term)
    stdin = io.TextIOWrapper(sys.stdin.buffer, encoding="utf-8", errors="replace", newline="\n")
    stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8", newline="\n", write_through=True)
    try:
        server.serve(StdioChannel(stdin, stdout))
    except KeyboardInterrupt:
        log.info("terminated")
        server.shutdown()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
