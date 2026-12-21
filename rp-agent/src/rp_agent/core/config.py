"""Server configuration: ~/.config/rp-agent/config.toml, then command-line flags (flags win).

    allow_destructive = false
    allow_fpga_load = false
    allow_admin = false          # reserved: no admin tools in this phase
    require_lease = false        # configure actions only under an own lease
    runs_dir = "~/.local/share/rp-agent/runs"
    max_runs = 500
    max_bytes = 2000000000
    lease_ttl_s = 600
    extensions = ["~/pintest/rp-agent-extension.json"]   # core/extensions.py

    [discover]
    ssh_config = true            # Host entries of ~/.ssh/config matching ssh_pattern
    ssh_pattern = "rp*"
    mdns = true                  # avahi-browse, if installed
    broadcast = true             # UDP 18902 of the streaming server (only when it runs)

    [limits]
    amplitude_v = 1.0            # default: dac_out_full_scale_v of the model
    offset_v = 1.0

    [boards.rp33]
    host = "root@192.168.1.33"   # optional: an address other than the alias
    amplitude_v = 0.5

Python 3.11+ reads it with tomllib; on 3.10 a small parser takes the subset above (tables,
strings, numbers, booleans, arrays of those).
"""

from __future__ import annotations

import os
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

try:  # Python 3.11+
    import tomllib as _toml  # type: ignore[import-not-found]
except ModuleNotFoundError:  # pragma: no cover - 3.10
    _toml = None


def default_config_path() -> Path:
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.join(os.path.expanduser("~"), ".config")
    return Path(base) / "rp-agent" / "config.toml"


def default_runs_dir() -> Path:
    base = os.environ.get("XDG_DATA_HOME") or os.path.join(os.path.expanduser("~"), ".local", "share")
    return Path(base) / "rp-agent" / "runs"


def cache_root() -> Path:
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(os.path.expanduser("~"), ".cache")
    return Path(base) / "rp-agent"


@dataclass
class BoardConfig:
    alias: str
    host: str | None = None
    amplitude_v: float | None = None
    offset_v: float | None = None


@dataclass
class Config:
    allow_destructive: bool = False
    allow_fpga_load: bool = False
    allow_admin: bool = False
    require_lease: bool = False
    runs_dir: Path = field(default_factory=default_runs_dir)
    max_runs: int = 500
    max_bytes: int = 2_000_000_000
    lease_ttl_s: float = 600.0
    discover_ssh_config: bool = True
    discover_ssh_pattern: str = "rp*"
    discover_mdns: bool = True
    discover_broadcast: bool = True
    amplitude_v: float | None = None
    offset_v: float | None = None
    boards: dict[str, BoardConfig] = field(default_factory=dict)
    extensions: list[Path] = field(default_factory=list)

    def board(self, alias: str) -> BoardConfig | None:
        return self.boards.get(alias)


def load(path: Path | None = None) -> Config:
    path = path or default_config_path()
    if not path.is_file():
        return Config()
    return from_dict(parse_toml(path.read_text(encoding="utf-8")))


def from_dict(data: dict) -> Config:
    c = Config()
    for key in ("allow_destructive", "allow_fpga_load", "allow_admin", "require_lease"):
        if key in data:
            setattr(c, key, _bool(data[key], key))
    if "runs_dir" in data:
        c.runs_dir = Path(os.path.expanduser(str(data["runs_dir"])))
    for key in ("max_runs", "max_bytes"):
        if key in data:
            setattr(c, key, int(data[key]))
    ext = data.get("extensions", [])
    if not isinstance(ext, list) or not all(isinstance(e, str) for e in ext):
        raise ValueError("extensions must be a list of paths")
    c.extensions = [Path(os.path.expanduser(e)) for e in ext]
    if "lease_ttl_s" in data:
        c.lease_ttl_s = float(data["lease_ttl_s"])
    disc = data.get("discover", {})
    c.discover_ssh_config = _bool(disc.get("ssh_config", True), "discover.ssh_config")
    c.discover_ssh_pattern = str(disc.get("ssh_pattern", "rp*"))
    c.discover_mdns = _bool(disc.get("mdns", True), "discover.mdns")
    c.discover_broadcast = _bool(disc.get("broadcast", True), "discover.broadcast")
    lim = data.get("limits", {})
    c.amplitude_v = _float_or_none(lim.get("amplitude_v"))
    c.offset_v = _float_or_none(lim.get("offset_v"))
    for alias, b in (data.get("boards") or {}).items():
        if not isinstance(b, dict):
            raise ValueError(f"[boards.{alias}] must be a table")
        c.boards[alias] = BoardConfig(alias, b.get("host"), _float_or_none(b.get("amplitude_v")),
                                      _float_or_none(b.get("offset_v")))
    return c


def _bool(v: Any, key: str) -> bool:
    if isinstance(v, bool):
        return v
    raise ValueError(f"{key} must be true or false")


def _float_or_none(v: Any) -> float | None:
    return None if v is None else float(v)


# --- TOML -------------------------------------------------------------------------------------

def parse_toml(text: str) -> dict:
    if _toml is not None:
        return _toml.loads(text)
    return parse_toml_subset(text)


_KEY = r"[A-Za-z0-9_-]+"
_TABLE_RE = re.compile(rf"^\[\s*({_KEY}(?:\s*\.\s*(?:{_KEY}|\"[^\"]*\"))*)\s*\]$")
_PAIR_RE = re.compile(rf"^({_KEY})\s*=\s*(.+)$")


def parse_toml_subset(text: str) -> dict:
    """Tables ([a], [a.b]), key = string | number | bool | [array]; # comments."""
    root: dict = {}
    table = root
    for n, raw in enumerate(text.splitlines(), 1):
        line = _strip_comment(raw).strip()
        if not line:
            continue
        m = _TABLE_RE.match(line)
        if m:
            table = root
            for part in re.split(r"\s*\.\s*", m.group(1)):
                table = table.setdefault(part.strip('"'), {})
                if not isinstance(table, dict):
                    raise ValueError(f"line {n}: {part} is not a table")
            continue
        m = _PAIR_RE.match(line)
        if not m:
            raise ValueError(f"line {n}: cannot read {raw.strip()!r}")
        table[m.group(1)] = _value(m.group(2).strip(), n)
    return root


def _strip_comment(line: str) -> str:
    quote = None
    for i, ch in enumerate(line):
        if quote:
            if ch == quote:
                quote = None
        elif ch in "\"'":
            quote = ch
        elif ch == "#":
            return line[:i]
    return line


def _value(text: str, n: int) -> Any:
    if text.startswith("[") and text.endswith("]"):
        inner = text[1:-1].strip()
        return [] if not inner else [_value(p.strip(), n) for p in _split_array(inner)]
    if len(text) >= 2 and text[0] == text[-1] and text[0] in "\"'":
        body = text[1:-1]
        return body.encode().decode("unicode_escape") if text[0] == '"' else body
    if text in ("true", "false"):
        return text == "true"
    try:
        return int(text.replace("_", ""), 0)
    except ValueError:
        pass
    try:
        return float(text.replace("_", ""))
    except ValueError:
        raise ValueError(f"line {n}: cannot read the value {text!r}") from None


def _split_array(inner: str) -> list[str]:
    parts, cur, quote = [], "", None
    for ch in inner:
        if quote:
            cur += ch
            if ch == quote:
                quote = None
        elif ch in "\"'":
            quote = ch
            cur += ch
        elif ch == ",":
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        parts.append(cur)
    return parts
