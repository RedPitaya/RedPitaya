"""Extensions: board tools and MCP tools that are not part of the ecosystem (a customer image, an
evaluation project), declared in a JSON file and loaded with --extension FILE or `extensions = [...]`
of the server config.

    {
      "schema": "rp-agent-extension/1",
      "name": "pintest",
      "tools": [{"tool": "rp-pintest", "describe": "describe.json"}],
      "board_specs": [
        {"name": "rp_pintest_status", "tool": "rp-pintest", "actions": ["status", "coefs"],
         "description": "..."},
        {"name": "rp_pintest_run", "tool": "rp-pintest", "actions": ["arm", "run", "stop", "export"],
         "description": "...", "run": true, "files": true, "file_stem": "capture",
         "default_format": "csv", "run_actions": ["run", "export"]}
      ]
    }

`tools` adds board tools to the whitelist of the server (they run from /opt/redpitaya/bin like the
ecosystem tools); `describe` (relative to the file) is the golden --describe of the tool: the schemas
before a board is connected and the mock board. A board tool must be an rp-cli tool (--json,
--describe). `board_specs` are the generated MCP tools, with the fields of the built-in ones
(drivers/tools.py BoardSpec). An extension cannot replace an ecosystem tool or an MCP tool.
"""

from __future__ import annotations

import json
import re
from dataclasses import dataclass, field
from pathlib import Path

SCHEMA = "rp-agent-extension/1"
TOOL_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]{0,63}$")
SPEC_NAME_RE = re.compile(r"^rp_[a-z0-9_]{1,60}$")

# BoardSpec fields an extension may set, with their JSON types.
SPEC_FIELDS = {
    "name": str, "tool": str, "actions": list, "description": str, "run": bool, "files": bool,
    "file_stem": str, "limits": bool, "amp_peak": bool, "run_actions": list, "default_format": str,
    "exclude": list, "fpga_gated": list, "renames": list,
}
SPEC_REQUIRED = ("name", "tool", "description")


class ExtensionError(ValueError):
    pass


@dataclass
class Extension:
    name: str
    path: Path
    tools: dict[str, Path | None] = field(default_factory=dict)   # board tool -> golden --describe
    specs: list[dict] = field(default_factory=list)               # BoardSpec fields


def load(path: Path | str) -> Extension:
    path = Path(path).expanduser()
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        raise ExtensionError(f"{path}: {exc}") from None
    if not isinstance(data, dict) or data.get("schema") != SCHEMA:
        raise ExtensionError(f"{path}: not {SCHEMA}")
    name = data.get("name")
    if not isinstance(name, str) or not name:
        raise ExtensionError(f"{path}: no name")
    ext = Extension(name, path)
    for i, t in enumerate(data.get("tools") or []):
        tool = t.get("tool") if isinstance(t, dict) else None
        if not isinstance(tool, str) or not TOOL_RE.match(tool):
            raise ExtensionError(f"{path}: tools[{i}]: not a tool name: {tool!r}")
        desc = t.get("describe")
        dpath = None
        if desc is not None:
            if not isinstance(desc, str):
                raise ExtensionError(f"{path}: tools[{i}].describe must be a path")
            dpath = (path.parent / desc).resolve()
            try:
                d = json.loads(dpath.read_text(encoding="utf-8"))
            except (OSError, ValueError) as exc:
                raise ExtensionError(f"{path}: tools[{i}].describe: {exc}") from None
            if not isinstance(d, dict) or d.get("tool") != tool:
                raise ExtensionError(f"{path}: {dpath} is not the --describe of {tool}")
        ext.tools[tool] = dpath
    for i, s in enumerate(data.get("board_specs") or []):
        if not isinstance(s, dict):
            raise ExtensionError(f"{path}: board_specs[{i}] must be an object")
        for key, value in s.items():
            want = SPEC_FIELDS.get(key)
            if want is None:
                raise ExtensionError(f"{path}: board_specs[{i}]: unknown field {key!r}")
            if not isinstance(value, want) and not (value is None and key in ("actions", "run_actions")):
                raise ExtensionError(f"{path}: board_specs[{i}].{key} must be {want.__name__}")
        for key in SPEC_REQUIRED:
            if key not in s:
                raise ExtensionError(f"{path}: board_specs[{i}]: no {key}")
        if not SPEC_NAME_RE.match(s["name"]):
            raise ExtensionError(f"{path}: board_specs[{i}]: MCP tool name {s['name']!r} must match rp_[a-z0-9_]+")
        if s["tool"] not in ext.tools:
            raise ExtensionError(f"{path}: board_specs[{i}]: {s['tool']} is not in the tools of this extension")
        for key in ("actions", "run_actions", "exclude", "fpga_gated"):
            if s.get(key) is not None and not all(isinstance(x, str) for x in s[key]):
                raise ExtensionError(f"{path}: board_specs[{i}].{key} must be a list of strings")
        renames = s.get("renames") or []
        if not all(isinstance(r, list) and len(r) == 2 and all(isinstance(x, str) for x in r) for r in renames):
            raise ExtensionError(f"{path}: board_specs[{i}].renames must be [[option, property], ...]")
        ext.specs.append(dict(s))
    if not ext.specs:
        raise ExtensionError(f"{path}: no board_specs")
    return ext


def check_conflicts(exts: list[Extension], builtin_tools: tuple[str, ...], builtin_specs: set[str]) -> None:
    """An extension adds names only: no ecosystem tool, no MCP tool of the server or of another extension."""
    tools: dict[str, str] = {}
    specs: dict[str, str] = {}
    for ext in exts:
        for tool in ext.tools:
            if tool in builtin_tools:
                raise ExtensionError(f"{ext.path}: {tool} is an ecosystem tool")
            if tool in tools:
                raise ExtensionError(f"{ext.path}: {tool} is also in {tools[tool]}")
            tools[tool] = str(ext.path)
        for s in ext.specs:
            if s["name"] in builtin_specs:
                raise ExtensionError(f"{ext.path}: {s['name']} is a tool of the server")
            if s["name"] in specs:
                raise ExtensionError(f"{ext.path}: {s['name']} is also in {specs[s['name']]}")
            specs[s["name"]] = str(ext.path)
