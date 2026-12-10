"""Finding boards (design 3.3, user decision 2): the config, Host entries of ~/.ssh/config, mDNS
(avahi-browse, if installed) and, as an extra, the UDP 18902 announcements of the streaming server
(only while it runs). Every candidate is asked `profiles --json` with a short timeout.
"""

from __future__ import annotations

import fnmatch
import logging
import shutil
import socket
import subprocess
import threading
import time
from pathlib import Path

from rp_agent.core import errors
from rp_agent.core.config import Config
from rp_agent.core.golden import Golden
from rp_agent.core.safety import check_board
from rp_agent.drivers.transport import Transport

log = logging.getLogger("rp_agent.discover")

BROADCAST_PORT = 18902


def ssh_config_hosts(path: Path, pattern: str = "rp*") -> list[str]:
    """Host names of an ssh config (no wildcards) that match `pattern`; Include is not followed."""
    if not path.is_file():
        return []
    hosts: list[str] = []
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        key, _, rest = line.replace("=", " ", 1).partition(" ")
        if key.lower() != "host":
            continue
        for name in rest.split():
            if any(c in name for c in "*?!") or not fnmatch.fnmatchcase(name, pattern):
                continue
            if name not in hosts:
                hosts.append(name)
    return hosts


def parse_avahi(text: str) -> list[tuple[str, str]]:
    """(hostname, address) of `avahi-browse -rtp` lines of Red Pitaya boards (rp-xxxxxx.local)."""
    out: list[tuple[str, str]] = []
    for line in text.splitlines():
        parts = line.split(";")
        if len(parts) < 9 or parts[0] != "=":
            continue
        host, addr = parts[6], parts[7]
        if host.lower().startswith("rp-") and (host, addr) not in out and ":" not in addr:
            out.append((host, addr))
    return out


def mdns_hosts(timeout_s: float = 3.0) -> list[tuple[str, str]]:
    exe = shutil.which("avahi-browse")
    if exe is None:
        return []
    try:
        proc = subprocess.run([exe, "-rtp", "_ssh._tcp"], capture_output=True, text=True, timeout=timeout_s)
    except (OSError, subprocess.SubprocessError) as exc:
        log.info("avahi-browse: %s", exc)
        return []
    return parse_avahi(proc.stdout)


def parse_announcement(data: bytes) -> dict | None:
    """The streaming server says "<mac>\\n<host>\\n<M|S|C|N>\\n<model> [features]\\n"."""
    try:
        lines = data.decode("utf-8", "replace").split("\n")
    except Exception:  # noqa: BLE001
        return None
    if len(lines) < 4 or lines[2] not in ("M", "S"):
        return None
    model, _, features = lines[3].partition(" ")
    try:
        model_id = int(model)
    except ValueError:
        return None
    return {"mac": lines[0], "host": lines[1], "mode": lines[2], "model_id": model_id, "features": features}


def broadcast_hosts(timeout_s: float = 2.0, port: int = BROADCAST_PORT) -> list[dict]:
    found: dict[str, dict] = {}
    try:
        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    except OSError:
        return []
    try:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        if hasattr(socket, "SO_REUSEPORT"):
            try:
                sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
            except OSError:
                pass
        sock.bind(("", port))
        deadline = time.monotonic() + timeout_s
        while (left := deadline - time.monotonic()) > 0:
            sock.settimeout(left)
            try:
                data, (addr, _) = sock.recvfrom(2048)
            except socket.timeout:
                break
            ann = parse_announcement(data)
            if ann:
                ann["address"] = addr
                found.setdefault(ann["mac"], ann)
    except OSError as exc:
        log.info("broadcast listen on %d: %s", port, exc)
    finally:
        sock.close()
    return list(found.values())


def discover(transport: Transport, config: Config, golden: Golden | None, *, ssh_config: Path | None = None,
             probe_s: float = 3.0, listen_s: float = 2.0, mdns: bool | None = None,
             broadcast: bool | None = None, extra: list[str] | None = None) -> dict:
    cands: dict[str, set[str]] = {}

    def add(board: str, source: str) -> None:
        try:
            check_board(board)
        except ValueError:
            return
        cands.setdefault(board, set()).add(source)

    for alias in config.boards:
        add(alias, "config")
    for b in extra or []:
        add(b, "argument")
    if config.discover_ssh_config:
        path = ssh_config or Path.home() / ".ssh" / "config"
        for h in ssh_config_hosts(path, config.discover_ssh_pattern):
            add(h, "ssh_config")
    notes: list[str] = []
    use_mdns = config.discover_mdns if mdns is None else mdns
    use_bc = config.discover_broadcast if broadcast is None else broadcast
    bc_info: dict[str, dict] = {}
    threads = []
    if use_mdns:
        if shutil.which("avahi-browse") is None:
            notes.append("mDNS skipped: avahi-browse is not installed")
        else:
            res_m: list = []
            threads.append(threading.Thread(target=lambda: res_m.extend(mdns_hosts(listen_s + 1)), daemon=True))
    if use_bc:
        res_b: list = []
        threads.append(threading.Thread(target=lambda: res_b.extend(broadcast_hosts(listen_s)), daemon=True))
    for t in threads:
        t.start()
    for t in threads:
        t.join(listen_s + 5)
    if use_mdns and shutil.which("avahi-browse") is not None:
        for host, addr in res_m:  # type: ignore[possibly-undefined]
            add(f"root@{addr}", "mdns")
    if use_bc:
        for ann in res_b:  # type: ignore[possibly-undefined]
            board = f"root@{ann['address']}"
            add(board, "broadcast")
            bc_info[board] = ann
        if not res_b:  # type: ignore[possibly-undefined]
            notes.append("no streaming server announcements (they come only while it runs)")

    results: dict[str, dict] = {}

    def probe(board: str) -> None:
        res = transport.run(board, "profiles", [], timeout_s=probe_s)
        out = errors.outcome("profiles", res.exit_code, res.stdout, res.stderr, timed_out=res.timed_out)
        item: dict = {"board": board, "sources": sorted(cands[board]), "reachable": not out.is_error}
        if out.is_error:
            item["error"] = out.text
        else:
            b = (out.structured.get("result") or {}).get("board") or {}
            item["model_id"] = b.get("model_id")
            item["model_name"] = b.get("name")
            facts = golden.model_by_id(b["model_id"]) if golden and isinstance(b.get("model_id"), int) else None
            item["model_enum"] = facts["model_enum"] if facts else None
        if board in bc_info:
            item["mac"] = bc_info[board]["mac"]
        results[board] = item

    workers = [threading.Thread(target=probe, args=(b,), daemon=True) for b in cands]
    for w in workers:
        w.start()
    for w in workers:
        w.join(probe_s + 15)
    boards = [results.get(b, {"board": b, "sources": sorted(cands[b]), "reachable": False, "error": "no answer"})
              for b in cands]
    return {"boards": boards, "notes": notes}
