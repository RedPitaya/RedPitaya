"""Runs: runs/<id>/result.json (rp-agent-run/1) and the data files of one tool call (design 3.9).

id = YYYYmmdd-HHMMSS-<board>-<tool>-<4hex>; result.json is written atomically (.new + rename).
Old runs are removed first when there are more than max_runs or they take more than max_bytes.
"""

from __future__ import annotations

import json
import logging
import os
import re
import secrets
import shutil
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any

log = logging.getLogger("rp_agent.runs")

RUN_SCHEMA = "rp-agent-run/1"
STDERR_KEEP = 16 * 1024
_UNSAFE = re.compile(r"[^A-Za-z0-9.-]+")
_ID_RE = re.compile(r"^\d{8}-\d{6}-[A-Za-z0-9._-]+-[0-9a-f]{4}$")


@dataclass
class Run:
    id: str
    dir: Path


class RunStore:
    def __init__(self, root: Path, max_runs: int = 500, max_bytes: int = 2_000_000_000):
        self.root = Path(root)
        self.max_runs = max_runs
        self.max_bytes = max_bytes
        self._lock = threading.Lock()

    def create(self, board: str, tool: str) -> Run:
        stamp = time.strftime("%Y%m%d-%H%M%S")
        b = _UNSAFE.sub("_", board).strip("_.")[:40] or "board"
        t = _UNSAFE.sub("_", tool).strip("_.")[:40] or "tool"
        with self._lock:
            self.root.mkdir(parents=True, exist_ok=True)
            while True:
                rid = f"{stamp}-{b}-{t}-{secrets.token_hex(2)}"
                path = self.root / rid
                try:
                    path.mkdir()
                    break
                except FileExistsError:
                    continue
        return Run(rid, path)

    def write_result(self, run: Run, doc: dict) -> None:
        doc = dict(doc)
        doc.setdefault("schema", RUN_SCHEMA)
        doc.setdefault("id", run.id)
        stderr = doc.get("stderr")
        if isinstance(stderr, str) and len(stderr.encode()) > STDERR_KEEP:
            doc["stderr"] = "..." + stderr.encode()[-STDERR_KEEP:].decode("utf-8", "replace")
        tmp = run.dir / "result.json.new"
        tmp.write_text(json.dumps(doc, indent=1, ensure_ascii=False), encoding="utf-8")
        os.replace(tmp, run.dir / "result.json")
        self.cleanup(keep=run.id)

    def get(self, rid: str) -> dict | None:
        if not _ID_RE.match(rid):
            return None
        try:
            return json.loads((self.root / rid / "result.json").read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return None

    def list(self, limit: int = 20, board: str | None = None, tool: str | None = None) -> list[dict]:
        out: list[dict] = []
        for path in self._dirs_newest_first():
            doc = self.get(path.name)
            if doc is None:
                continue
            if board and (doc.get("board") or {}).get("alias") != board:
                continue
            if tool and tool not in (doc.get("tool"), doc.get("mcp_tool")):
                continue
            out.append(summarize(doc, path))
            if len(out) >= limit:
                break
        return out

    def _dirs_newest_first(self) -> list[Path]:
        if not self.root.is_dir():
            return []
        return sorted((p for p in self.root.iterdir() if p.is_dir() and _ID_RE.match(p.name)),
                      key=lambda p: p.name, reverse=True)

    def cleanup(self, keep: str | None = None) -> None:
        dirs = self._dirs_newest_first()
        total = 0
        for i, path in enumerate(dirs):
            size = sum(f.stat().st_size for f in path.rglob("*") if f.is_file())
            total += size
            if path.name == keep:
                continue
            if i >= self.max_runs or total > self.max_bytes:
                log.info("removing old run %s", path.name)
                shutil.rmtree(path, ignore_errors=True)


def summarize(doc: dict, path: Path) -> dict[str, Any]:
    env = doc.get("envelope") or {}
    err = env.get("error") or {}
    return {
        "id": doc.get("id"), "created": doc.get("created"), "board": (doc.get("board") or {}).get("alias"),
        "tool": doc.get("tool"), "mcp_tool": doc.get("mcp_tool"), "ok": env.get("ok"),
        "error": err.get("name"), "files": len(doc.get("files") or []),
        "verdict": (doc.get("verdict") or {}).get("verdict"), "dir": str(path),
    }
