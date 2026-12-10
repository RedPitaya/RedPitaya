"""The rp-cli/1 envelope: parsing the line of a tool and mapping its exit code to an MCP result.

The table (design 3.6): a tool error is a result with isError: true, the envelope as the tool
printed it in structuredContent, plus a "server" object with what the MCP server adds (exit code,
hint, retryable, report). No envelope (ssh failed, the tool crashed, it is missing) is E_TRANSPORT,
a code of this server outside the rp-cli range.
"""

from __future__ import annotations

import json
from dataclasses import dataclass
from typing import Any

ENVELOPE_SCHEMA = "rp-cli/1"

OK = 0
E_GENERIC = 1
E_PARAM = 2
E_RANGE = 3
E_BUSY = 4
E_TIMEOUT = 5
E_HW = 6
E_UNSUPPORTED = 7
E_INCOMPLETE = 8
E_INTERNAL = 9
E_IO = 10
E_INTERRUPTED = 130
# Not an rp-cli code (they are 0..10 and 130): the tool could not be reached or gave no envelope.
E_TRANSPORT = 1000
SSH_FAILED = 255  # the exit code of ssh itself when it cannot connect or authenticate

NAMES = {
    OK: "OK", E_GENERIC: "E_GENERIC", E_PARAM: "E_PARAM", E_RANGE: "E_RANGE", E_BUSY: "E_BUSY",
    E_TIMEOUT: "E_TIMEOUT", E_HW: "E_HW", E_UNSUPPORTED: "E_UNSUPPORTED", E_INCOMPLETE: "E_INCOMPLETE",
    E_INTERNAL: "E_INTERNAL", E_IO: "E_IO", E_INTERRUPTED: "E_INTERRUPTED", E_TRANSPORT: "E_TRANSPORT",
}

STDERR_KEEP = 4096  # bytes of stderr kept in details of E_TRANSPORT


@dataclass
class Outcome:
    is_error: bool
    text: str
    structured: dict


def parse_envelope(stdout: str) -> dict | None:
    """The last line of stdout that is an rp-cli/1 envelope, or None."""
    for line in reversed(stdout.splitlines()):
        line = line.strip()
        if not line.startswith("{"):
            continue
        try:
            obj = json.loads(line)
        except ValueError:
            continue
        if isinstance(obj, dict) and obj.get("schema") == ENVELOPE_SCHEMA and isinstance(obj.get("ok"), bool):
            return obj
    return None


def server_error(tool: str, code: int, message: str, remedy: str, details: dict | None = None,
                 server: dict | None = None) -> dict:
    """An envelope made by the server itself (wrong arguments, transport failure, a server bug)."""
    env = {
        "schema": ENVELOPE_SCHEMA, "tool": tool, "ok": False,
        "error": {"code": code, "name": NAMES.get(code, "E_GENERIC"), "message": message, "remedy": remedy,
                  "details": {"source": "server", **(details or {})}},
        "warnings": [], "elapsed_s": 0.0,
    }
    if server:
        env["server"] = server
    return env


def short_text(env: dict) -> str:
    """One line for `content`: OK with the warnings, or NAME: message. Remedy: ..."""
    if env.get("ok"):
        warnings = env.get("warnings") or []
        if not warnings:
            return "OK"
        msgs = "; ".join(str(w.get("message", w)) if isinstance(w, dict) else str(w) for w in warnings)
        return f"OK, {len(warnings)} warning{'s' if len(warnings) != 1 else ''}: {msgs}"
    err = env.get("error") or {}
    text = f"{err.get('name', 'E_GENERIC')}: {err.get('message', 'failed')}"
    if err.get("remedy"):
        text += f" Remedy: {err['remedy']}"
    hint = (env.get("server") or {}).get("hint")
    if hint:
        text += f" ({hint})"
    return text


def outcome(tool: str, exit_code: int, stdout: str, stderr: str, *, cancelled: bool = False,
            timed_out: bool = False, mcp_tool: str | None = None) -> Outcome:
    """Map what a tool run gave (exit code, stdout, stderr) to an MCP result (table 3.6)."""
    env = parse_envelope(stdout)
    server: dict[str, Any] = {"exit_code": exit_code}
    if cancelled:
        server["cancelled"] = True
    if timed_out:
        server["host_timeout"] = True

    if env is None:
        return _transport(tool, exit_code, stderr, server, cancelled, timed_out)

    env = dict(env)
    env["server"] = server
    if env["ok"]:
        if exit_code != OK:
            server["note"] = f"the envelope says ok but the exit code is {exit_code}"
        return Outcome(False, short_text(env), env)

    err = env.get("error") or {}
    code = err.get("code", exit_code)
    details = err.get("details") or {}
    help_name = mcp_tool or tool
    if code in (E_PARAM, E_RANGE):
        rng = details.get("range") if isinstance(details, dict) else None
        if isinstance(rng, dict) and "min" in rng and "max" in rng:
            server["range"] = [rng["min"], rng["max"]]
        server["hint"] = f"see rp_help tool={help_name}"
    elif code == E_BUSY:
        holder = details.get("holder") if isinstance(details, dict) else None
        server["holder"] = holder
        server["retryable"] = holder in ("tool", "lease")
    elif code == E_TIMEOUT:
        server["hint"] = "check the signal source and the trigger"
    elif code == E_INCOMPLETE:
        server["hint"] = "the data is incomplete; a file that was written is kept"
        server["partial"] = True
    elif code in (E_GENERIC, E_INTERNAL, E_IO):
        server["report"] = True
        server["hint"] = "an error of the tool: report it with its stderr"
        if stderr:
            server["stderr"] = _tail(stderr)
    elif code == E_INTERRUPTED:
        server["hint"] = ("cancelled by the client" if cancelled else
                          "the host timeout ran out" if timed_out else "interrupted on the board")
    return Outcome(True, short_text(env), env)


def _transport(tool: str, exit_code: int, stderr: str, server: dict, cancelled: bool,
               timed_out: bool) -> Outcome:
    tail = _tail(stderr)
    details: dict[str, Any] = {"exit_code": exit_code, "stderr": tail}
    if cancelled or timed_out:
        what = "cancelled by the client" if cancelled else "the host timeout ran out"
        message = f"{tool} was stopped ({what}) before it printed its result"
        remedy = "Run it again if it is still needed; check the board with rp_board_info."
        env = server_error(tool, E_INTERRUPTED, message, remedy, details, server)
        return Outcome(True, short_text(env), env)
    if exit_code == SSH_FAILED:
        message = "ssh could not reach the board (no route, no key, or the host key changed)"
        remedy = ("Check that 'ssh <board> true' works without a password (BatchMode); "
                  "'ssh -G <board>' shows the settings ssh uses.")
    elif exit_code == 127:
        message = f"{tool} is not on the board"
        remedy = "Update the ecosystem of the board to a version with the rp-cli tools."
    else:
        message = f"ssh or {tool} did not answer with an rp-cli/1 envelope (exit code {exit_code})"
        remedy = "See details.stderr; 'ssh -G <board>' shows the ssh settings. Report it if the tool crashed."
    env = server_error(tool, E_TRANSPORT, message, remedy, details, server)
    return Outcome(True, short_text(env), env)


def _tail(text: str) -> str:
    data = text.encode("utf-8", "replace")
    if len(data) <= STDERR_KEEP:
        return text
    return "..." + data[-STDERR_KEEP:].decode("utf-8", "replace")
