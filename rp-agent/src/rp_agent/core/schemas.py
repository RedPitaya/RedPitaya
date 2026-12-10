"""--describe (rp-cli-describe/1) -> an MCP tool: a flat input schema, an output schema, argv.

A pure function of the describe JSON (design 3.4):
- `board` (required) on every board tool; `action` (enum of the actions kept, default = the default
  action) when the tool covers more than one;
- an option is a property with its own name (snake_case): flag/bool -> boolean, int/uint/size ->
  integer, float/duration (seconds) -> number, enum -> string+enum, string/path -> string,
  key_value -> "KEY=VALUE" string; repeatable options and variadic arguments are arrays of those;
- the arguments of an action are properties too (`<action>_<arg>` when the name is not unique);
- range, unit, "only for action=X", requires/conflicts go into the description, never into
  oneOf/dependentRequired: the board checks them and E_PARAM comes back as a tool error;
- left out: destructive actions and options (unless allowed), the standard options, `--out` and
  `--force` (the server gives the files' places itself).
outputSchema: the rp-cli/1 envelope with `result` as a flat object of the top-level result fields
(objects and arrays without inner schemas).
"""

from __future__ import annotations

import math
import re
from dataclasses import dataclass, field
from typing import Any

SERVER_OPTIONS = frozenset({"out", "force"})
RESERVED = frozenset({"board", "action"})
NAME_RE = re.compile(r"^[a-zA-Z0-9_-]{1,64}$")
NUMBER_RE = re.compile(r"^-?[0-9.]")

FIELD_TYPES = {"string": "string", "float": "number", "uint": "integer", "int": "integer", "bool": "boolean"}


class ArgumentError(ValueError):
    """Arguments the schema allows but the tool would refuse (an option of another action)."""


@dataclass
class Param:
    prop: str                 # property name in the schema
    source: str               # "option" or "arg"
    name: str                 # option or argument name in the describe
    type: str                 # rp-cli type
    form: str | None = None   # the option form used on the command line
    actions: list[str] | None = None  # actions that take it (None: all)
    repeatable: bool = False
    infinite: bool = False
    action: str | None = None  # for an argument: its action
    index: int = 0             # for an argument: its place


@dataclass
class GeneratedTool:
    name: str
    tool: str                       # the board tool
    description: str
    input_schema: dict
    output_schema: dict
    annotations: dict
    actions: list[dict]             # kept actions (describe objects)
    default_action: str | None
    params: dict[str, Param] = field(default_factory=dict)
    with_board: bool = True

    def argv(self, args: dict) -> tuple[str | None, list[str]]:
        """The command line for validated arguments: (action, argv without the tool and --json)."""
        action = args.get("action") or self.default_action
        act = next((a for a in self.actions if a["name"] == action), None)
        if self.actions and act is None:
            raise ArgumentError(f"unknown action {action!r}")
        argv: list[str] = []
        if act is not None:
            argv.append(_long_form(act["forms"]))
        positionals: list[tuple[int, list[str]]] = []
        for key, value in args.items():
            if key in RESERVED:
                continue
            p = self.params.get(key)
            if p is None:
                raise ArgumentError(f"unknown argument {key!r}")
            if p.source == "arg":
                if p.action != action:
                    raise ArgumentError(f"{key} is an argument of action={p.action}, not of action={action}")
                values = value if isinstance(value, list) else [value]
                positionals.append((p.index, [_text(p, v) for v in values]))
                continue
            if p.actions is not None and action not in p.actions:
                raise ArgumentError(f"{key} is only for action={'/'.join(p.actions)}, not for action={action}")
            values = value if (p.repeatable and isinstance(value, list)) else [value]
            for v in values:
                if p.type == "flag":
                    if v:
                        argv.append(p.form)  # type: ignore[arg-type]
                    continue
                argv.append(f"{p.form}={_text(p, v)}")
        words = [w for _, ws in sorted(positionals, key=lambda x: x[0]) for w in ws]
        if any(w.startswith("-") and not NUMBER_RE.match(w) for w in words):
            argv.append("--")
        return action, argv + words


def _long_form(forms: list[str]) -> str:
    longs = [f for f in forms if f.startswith("--")]
    return max(longs, key=len) if longs else forms[0]


def _text(p: Param, v: Any) -> str:
    if isinstance(v, bool):
        return "true" if v else "false"
    if p.type == "duration" and isinstance(v, (int, float)) and v < 0 and p.infinite:
        return "inf"
    if isinstance(v, float):
        if v.is_integer() and abs(v) < 1e15:
            return str(int(v))
        return repr(v)
    return str(v)


def _value_schema(type_: str, minimum: Any, maximum: Any, enum: Any, infinite: bool) -> dict:
    s: dict[str, Any] = {}
    if type_ in ("flag", "bool"):
        s["type"] = "boolean"
    elif type_ in ("int", "uint", "size"):
        s["type"] = "integer"
    elif type_ in ("float", "duration"):
        s["type"] = "number"
    else:
        s["type"] = "string"
    if type_ == "enum" and enum:
        s["enum"] = list(enum)
    if s["type"] in ("integer", "number") and not infinite:
        if minimum is not None:
            s["minimum"] = minimum
        elif type_ in ("uint", "size"):
            s["minimum"] = 0
        if maximum is not None:
            s["maximum"] = maximum
    return s


def _range_text(type_: str, unit: str | None, minimum: Any, maximum: Any, enum: Any, infinite: bool) -> str:
    parts = []
    if type_ == "duration":
        parts.append("seconds" + ("; -1: no limit (inf)" if infinite else ""))
    elif unit:
        parts.append(f"unit {unit}")
    if minimum is not None or maximum is not None:
        lo = "" if minimum is None else _num(minimum)
        hi = "" if maximum is None else _num(maximum)
        parts.append(f"range [{lo}..{hi}]")
    if type_ == "key_value":
        keys = ", ".join(enum) if enum else "KEY"
        parts.append(f"KEY=VALUE, keys: {keys}")
    return "; ".join(parts)


def _num(v: Any) -> str:
    if isinstance(v, float) and v.is_integer() and abs(v) < 1e15:
        return str(int(v))
    return str(v)


def _default_ok(schema: dict, default: Any) -> bool:
    from rp_agent.mcp.schema import validate
    if default is None or (isinstance(default, float) and not math.isfinite(default)):
        return False
    return not validate(default, schema)


def build_tool(describe: dict, name: str | None = None, *, actions: list[str] | None = None,
               allow_destructive: bool = False, exclude_options: tuple[str, ...] = (),
               renames: dict[str, str] | None = None,
               with_board: bool = True, description: str | None = None, note: str | None = None) -> GeneratedTool:
    tool = describe["tool"]
    name = name or "rp_" + re.sub(r"[^a-zA-Z0-9_]", "_", tool)
    if not NAME_RE.match(name):
        raise ValueError(f"bad MCP tool name {name!r}")

    def allowed_kind(kind: str) -> bool:
        return allow_destructive or kind != "destructive"

    kept = [a for a in describe["actions"] if allowed_kind(a["kind"]) and (actions is None or a["name"] in actions)]
    if actions is not None:
        unknown = set(actions) - {a["name"] for a in describe["actions"]}
        if unknown:
            raise ValueError(f"{tool} has no action {sorted(unknown)}")
    kept_names = [a["name"] for a in kept]
    default_action = next((a["name"] for a in kept if a["default"]), kept_names[0] if kept_names else None)
    if describe["actions"] and not kept:
        raise ValueError(f"{tool}: no action left after the filter")

    options = {o["name"]: o for o in describe["options"]
               if not o["standard"] and o["name"] not in SERVER_OPTIONS and o["name"] not in exclude_options
               and allowed_kind(o["kind"])}

    # Which kept actions take each option (None: every kept action).
    takers: dict[str, list[str] | None] = {}
    for oname in options:
        if not kept:
            takers[oname] = None
            continue
        users = [a["name"] for a in kept if a["options"] is None or oname in a["options"]]
        if users:
            takers[oname] = None if len(users) == len(kept) else users

    props: dict[str, dict] = {}
    params: dict[str, Param] = {}
    required: list[str] = []
    if with_board:
        props["board"] = {"type": "string", "description": "The board: an ssh alias (~/.ssh/config) or user@host"}
        required.append("board")
    if len(kept) > 1:
        lines = "; ".join(f"{a['name']}: {a['help']}" for a in kept)
        props["action"] = {"type": "string", "enum": kept_names, "default": default_action,
                           "description": f"What to do ({lines})"}

    for oname, o in options.items():
        if oname not in takers:
            continue
        prop = (renames or {}).get(oname) or oname.replace("-", "_")
        if prop in RESERVED:
            prop = "opt_" + prop
        item = _value_schema(o["type"], o["minimum"], o["maximum"], o["enum"], o["infinite"])
        schema = {"type": "array", "items": item} if o["repeatable"] else dict(item)
        text = [o["help"].rstrip(".")]
        rng = _range_text(o["type"], o["unit"], o["minimum"], o["maximum"], o["enum"], o["infinite"])
        if rng:
            text.append(rng)
        only = takers[oname]
        if only is not None:
            text.append("only for action=" + "/".join(only))
        if o["requires"]:
            text.append("needs " + ", ".join(o["requires"]))
        if o["conflicts"]:
            text.append("not with " + ", ".join(o["conflicts"]))
        if o["repeatable"]:
            text.append("repeatable: a list")
        if o.get("deprecated"):
            dep = o["deprecated"]
            text.append("deprecated" + (f", use {dep['replacement']}" if dep.get("replacement") else ""))
        schema["description"] = "; ".join(text)
        if o["default"] is not None and o["type"] != "flag" and _default_ok(schema, o["default"]):
            schema["default"] = o["default"]
        if o["required"] and only is None:
            required.append(prop)
        props[prop] = schema
        params[prop] = Param(prop, "option", oname, o["type"], _long_form(o["forms"]), only,
                             o["repeatable"], o["infinite"])

    arg_count: dict[str, int] = {}
    for a in kept:
        for g in a["args"]:
            arg_count[g["name"]] = arg_count.get(g["name"], 0) + 1
    for a in kept:
        for i, g in enumerate(a["args"]):
            prop = g["name"].replace("-", "_")
            if arg_count[g["name"]] > 1 or prop in props:
                prop = f"{a['name']}_{prop}"
            item = _value_schema(g["type"], g["minimum"], g["maximum"], g["enum"], False)
            schema = {"type": "array", "items": item, "minItems": 1 if g["required"] else 0} if g["variadic"] else dict(item)
            text = [g["help"].rstrip(".") or g["name"]]
            rng = _range_text(g["type"], None, g["minimum"], g["maximum"], g["enum"], False)
            if rng:
                text.append(rng)
            text.append(f"argument of action={a['name']}" + (" (required there)" if g["required"] else ""))
            if g["variadic"]:
                text.append("a list")
            schema["description"] = "; ".join(text)
            if g["required"] and len(kept) == 1:
                required.append(prop)
            props[prop] = schema
            params[prop] = Param(prop, "arg", g["name"], g["type"], None, [a["name"]], g["variadic"],
                                 False, a["name"], i)

    input_schema: dict[str, Any] = {"type": "object", "properties": props, "additionalProperties": False}
    if required:
        input_schema["required"] = required

    desc = description or describe["summary"]
    if describe.get("model"):
        desc += f" Ranges are for {describe['model']['name']}."
    if note:
        desc += " " + note

    read_only = all(a["kind"] == "read" for a in kept) and all(
        options[p.name]["kind"] == "read" for p in params.values() if p.source == "option")
    destructive = any(a["kind"] == "destructive" for a in kept)
    annotations = {"readOnlyHint": read_only, "destructiveHint": destructive,
                   "idempotentHint": False, "openWorldHint": False}
    return GeneratedTool(name, tool, desc, input_schema, output_schema(describe, kept_names or None),
                         annotations, kept, default_action, params, with_board)


def output_schema(describe: dict, actions: list[str] | None) -> dict:
    result: dict[str, dict] = {}
    for f in describe["result_fields"]:
        if actions is not None and f["action"] is not None and f["action"] not in actions:
            continue
        path = f["path"]
        head = re.split(r"[.\[]", path, maxsplit=1)[0]
        rest = path[len(head):]
        if rest.startswith("[]"):
            new = {"type": "array"}
        elif rest:
            new = {"type": "object"}
        else:
            t = FIELD_TYPES.get(f["type"])
            new = {} if t is None else {"type": [t, "null"] if f["nullable"] else t}
            unit = f" ({f['unit']})" if f["unit"] else ""
            new["description"] = f["help"] + unit
        old = result.get(head)
        if old is None:
            result[head] = new
        else:
            result[head] = _merge(old, new)
    return {
        "type": "object",
        "properties": {
            "schema": {"type": "string"},
            "tool": {"type": "string"},
            "ok": {"type": "boolean"},
            "result": {"type": "object", "properties": result},
            "error": {"type": "object"},
            "warnings": {"type": "array"},
            "elapsed_s": {"type": "number"},
            "server": {"type": "object"},
        },
        "required": ["schema", "tool", "ok"],
    }


def _merge(a: dict, b: dict) -> dict:
    if "type" not in a or "type" not in b:
        return {k: v for k, v in a.items() if k != "type"}
    ta = a["type"] if isinstance(a["type"], list) else [a["type"]]
    tb = b["type"] if isinstance(b["type"], list) else [b["type"]]
    types = list(dict.fromkeys(ta + tb))
    if "integer" in types and "number" in types:
        types.remove("integer")
    out = dict(a)
    out["type"] = types[0] if len(types) == 1 else types
    return out
