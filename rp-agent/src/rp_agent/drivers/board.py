"""The context of a board: model, ecosystem version, the --describe of its tools (cached).

Connecting (rp_board_info): `profiles --json` (model), /opt/redpitaya/version.txt (ecosystem),
`profiles --status --json`, then `--describe` of every whitelisted tool in one round trip unless the
cache has them. The cache key is the model + the ecosystem version (+ a hash of the user-defined
profile keys when any is set: `profiles --write` changes ranges such as the ADC rate).
"""

from __future__ import annotations

import hashlib
import json
import logging
import os
import re
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path

from rp_agent.core import errors
from rp_agent.core.cancel import CancelToken
from rp_agent.core.golden import Golden
from rp_agent.core.safety import BOARD_TOOLS, board_tools, check_board
from rp_agent.drivers.transport import VERSION_FILE, Transport

log = logging.getLogger("rp_agent.board")

DESCRIBE_SCHEMA = "rp-cli-describe/1"
_SAFE = re.compile(r"[^A-Za-z0-9._+-]")


def default_cache_dir() -> Path:
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache")
    return Path(base) / "rp-agent" / "describe"


def _safe(part: str) -> str:
    return _SAFE.sub("_", part)[:80] or "_"


class DescribeCache:
    """<root>/<model_enum>/<ecosystem>[+<variant>]/<tool>.json and _index.json (missing tools)."""

    def __init__(self, root: Path | None):
        self.root = Path(root) if root else None

    def _dir(self, model_enum: str, ecosystem: str, variant: str | None) -> Path:
        assert self.root is not None
        eco = _safe(ecosystem) + (f"+{_safe(variant)}" if variant else "")
        return self.root / _safe(model_enum) / eco

    def load(self, model_enum: str, ecosystem: str, variant: str | None) -> tuple[dict, dict] | None:
        if self.root is None:
            return None
        d = self._dir(model_enum, ecosystem, variant)
        try:
            index = json.loads((d / "_index.json").read_text(encoding="utf-8"))
            describes = {t: json.loads((d / f"{t}.json").read_text(encoding="utf-8")) for t in index["tools"]}
        except (OSError, ValueError, KeyError):
            return None
        return describes, dict(index.get("missing", {}))

    def store(self, model_enum: str, ecosystem: str, variant: str | None, describes: dict, missing: dict) -> None:
        if self.root is None:
            return
        d = self._dir(model_enum, ecosystem, variant)
        try:
            d.mkdir(parents=True, exist_ok=True)
            for tool, desc in describes.items():
                _atomic_write(d / f"{tool}.json", json.dumps(desc, separators=(",", ":")))
            _atomic_write(d / "_index.json", json.dumps(
                {"tools": sorted(describes), "missing": missing, "created": time.strftime("%Y-%m-%dT%H:%M:%S")}))
        except OSError as exc:
            log.warning("cannot write the describe cache %s: %s", d, exc)


def _atomic_write(path: Path, text: str) -> None:
    tmp = path.with_name(path.name + ".new")
    tmp.write_text(text, encoding="utf-8")
    os.replace(tmp, path)


@dataclass
class Board:
    alias: str
    model_id: int | None
    model_enum: str
    model_name: str | None
    ecosystem: str | None
    profiles: dict
    status: dict | None
    facts: dict | None
    describes: dict[str, dict] = field(default_factory=dict)
    missing: dict[str, str] = field(default_factory=dict)
    cache: str = "off"
    warnings: list[str] = field(default_factory=list)
    os: str | None = None                  # monitor --versions: os
    calibration_source: str | None = None  # calib (read): source of the calibration in use

    def summary(self) -> dict:
        tools = {}
        for t in board_tools():
            if t in self.describes:
                d = self.describes[t]
                tools[t] = {"available": True, "version": d.get("version") or None,
                            "actions": [a["name"] for a in d["actions"] if a["kind"] != "destructive"]}
            else:
                fix = ("update the ecosystem of the board to a version with the rp-cli tools" if t in BOARD_TOOLS
                       else "an extension tool: install it into /opt/redpitaya/bin of the board")
                tools[t] = {"available": False, "reason": self.missing.get(t, "not on the board") + "; " + fix}
        return {
            "board": self.alias,
            "model": {"id": self.model_id, "enum": self.model_enum, "name": self.model_name},
            "ecosystem": self.ecosystem,
            "os": self.os,
            "calibration_source": self.calibration_source,
            "facts": self.facts,
            "profiles": self.profiles,
            "status": self.status,
            "tools": tools,
            "describe_cache": self.cache,
            "warnings": self.warnings,
        }


class BoardError(Exception):
    def __init__(self, outcome: errors.Outcome):
        super().__init__(outcome.text)
        self.outcome = outcome


class Boards:
    def __init__(self, transport: Transport, golden: Golden | None, cache: DescribeCache):
        self.transport = transport
        self.golden = golden
        self.cache = cache
        self._boards: dict[str, Board] = {}
        self._lock = threading.Lock()

    def get(self, alias: str) -> Board | None:
        with self._lock:
            return self._boards.get(alias)

    def all(self) -> list[Board]:
        with self._lock:
            return list(self._boards.values())

    def connect(self, alias: str, cancel: CancelToken | None = None, refresh: bool = False) -> Board:
        check_board(alias)
        res = self.transport.run(alias, "profiles", [], timeout_s=20, cancel=cancel)
        out = errors.outcome("profiles", res.exit_code, res.stdout, res.stderr,
                             cancelled=res.cancelled, timed_out=res.timed_out, mcp_tool="rp_board_info")
        if out.is_error:
            raise BoardError(out)
        profiles = out.structured.get("result") or {}
        warnings = [str(w.get("message")) for w in out.structured.get("warnings") or [] if isinstance(w, dict)]

        model_id = (profiles.get("board") or {}).get("model_id")
        facts = self.golden.model_by_id(model_id) if (self.golden and isinstance(model_id, int)) else None
        if facts is not None:
            model_enum, model_name = facts["model_enum"], facts["model_name"]
        else:
            model_enum = f"model_{model_id}"
            model_name = (profiles.get("board") or {}).get("name")
            warnings.append(f"model id {model_id} is not in board_models.json: no host-side limits for it")

        ecosystem = parse_version_file(self.transport.read_text(alias, VERSION_FILE))
        if ecosystem is None:
            warnings.append(f"{VERSION_FILE} not readable: the describe cache is not used")

        st = self.transport.run(alias, "profiles", ["--status"], timeout_s=20, cancel=cancel)
        st_out = errors.outcome("profiles", st.exit_code, st.stdout, st.stderr)
        status = st_out.structured.get("result") if not st_out.is_error else None
        if st_out.is_error:
            warnings.append(f"profiles --status: {st_out.text}")

        variant = _variant(profiles)
        cached = None if (refresh or ecosystem is None) else self.cache.load(model_enum, ecosystem, variant)
        if cached is not None:
            describes, missing = cached
            cache_state = "hit"
        else:
            describes, missing = self._describe(alias)
            cache_state = "off" if (self.cache.root is None or ecosystem is None) else "miss"
            if ecosystem is not None:
                self.cache.store(model_enum, ecosystem, variant, describes, missing)

        board = Board(alias, model_id, model_enum, model_name, ecosystem, profiles, status, facts,
                      describes, missing, cache_state, warnings)
        board.os = self._read_field(alias, "monitor", ["--versions"], "os", describes, cancel)
        board.calibration_source = self._read_field(alias, "calib", [], "source", describes, cancel)
        with self._lock:
            self._boards[alias] = board
        log.info("board %s: %s, ecosystem %s, %d tools (cache %s)", alias, model_enum, ecosystem,
                 len(describes), cache_state)
        return board

    def _read_field(self, alias: str, tool: str, args: list[str], key: str, describes: dict,
                    cancel: CancelToken | None) -> str | None:
        """One string field of a read-only call for result.json (None if the tool is not there or fails)."""
        if tool not in describes:
            return None
        res = self.transport.run(alias, tool, args, timeout_s=15, cancel=cancel)
        out = errors.outcome(tool, res.exit_code, res.stdout, res.stderr)
        value = None if out.is_error else (out.structured.get("result") or {}).get(key)
        return value if isinstance(value, str) and value else None

    def _describe(self, alias: str) -> tuple[dict, dict]:
        got = self.transport.describe_all(alias, list(board_tools()), timeout_s=60)
        describes: dict[str, dict] = {}
        missing = dict(got.missing)
        for tool, line in got.lines.items():
            try:
                d = json.loads(line)
            except ValueError:
                missing[tool] = "--describe printed no JSON"
                continue
            if not isinstance(d, dict) or d.get("schema") != DESCRIBE_SCHEMA:
                missing[tool] = f"--describe is not {DESCRIBE_SCHEMA}"
                continue
            describes[tool] = d
        return describes, missing


def parse_version_file(text: str | None) -> str | None:
    """The ecosystem version of /opt/redpitaya/version.txt: "Version: 3.04-7b72686cc" (+ "-b<Build>").

    The file is a banner of '#' lines with "# Version: ..." and "# Build: ..."; an old file that is
    only the version string is taken as it is.
    """
    if not text:
        return None
    fields: dict[str, str] = {}
    plain: list[str] = []
    for raw in text.splitlines():
        line = raw.strip().lstrip("#").strip()
        if not line:
            continue
        key, sep, value = line.partition(":")
        if sep and key.strip().lower() in ("version", "build", "branch") and value.strip():
            fields[key.strip().lower()] = value.strip()
        elif not raw.strip().startswith("#") and not sep:
            plain.append(line)
    version = fields.get("version") or (plain[0] if plain else None)
    if not version:
        return None
    if fields.get("build") and fields["build"] not in version:
        version = f"{version}-b{fields['build']}"
    return version[:64]


def _variant(profiles: dict) -> str | None:
    user = profiles.get("user_defined")
    if not isinstance(user, dict):
        return None
    if not any(isinstance(v, dict) and v.get("overridden") for v in user.values()):
        return None
    return hashlib.sha256(json.dumps(user, sort_keys=True).encode()).hexdigest()[:8]
