"""JSON-RPC 2.0 over stdio: one message per line (UTF-8, '\\n'), stdout carries only the protocol."""

from __future__ import annotations

import json
import logging
import threading
from typing import IO, Any

log = logging.getLogger("rp_agent.jsonrpc")

PARSE_ERROR = -32700
INVALID_REQUEST = -32600
METHOD_NOT_FOUND = -32601
INVALID_PARAMS = -32602
INTERNAL_ERROR = -32603


class RpcError(Exception):
    """A JSON-RPC error answered to a request (not a tool error: those are results)."""

    def __init__(self, code: int, message: str, data: Any = None):
        super().__init__(message)
        self.code = code
        self.message = message
        self.data = data

    def to_json(self) -> dict:
        err = {"code": self.code, "message": self.message}
        if self.data is not None:
            err["data"] = self.data
        return err


def is_valid_id(value: Any) -> bool:
    # JSON-RPC allows null, MCP does not: a request id is a string or an integer.
    return isinstance(value, str) or (isinstance(value, int) and not isinstance(value, bool))


def response(req_id: Any, result: Any) -> dict:
    return {"jsonrpc": "2.0", "id": req_id, "result": result}


def error_response(req_id: Any, err: RpcError) -> dict:
    return {"jsonrpc": "2.0", "id": req_id, "error": err.to_json()}


def notification(method: str, params: dict | None = None) -> dict:
    msg: dict = {"jsonrpc": "2.0", "method": method}
    if params is not None:
        msg["params"] = params
    return msg


class StdioChannel:
    """Reads lines from `inp`, writes whole lines to `out` under a lock (several threads answer)."""

    def __init__(self, inp: IO[str], out: IO[str]):
        self._inp = inp
        self._out = out
        self._lock = threading.Lock()

    def read(self) -> str | None:
        """The next non-empty line without '\\n'; None at EOF."""
        while True:
            line = self._inp.readline()
            if line == "":
                return None
            line = line.strip()
            if line:
                return line

    def write(self, message: Any) -> None:
        data = json.dumps(message, ensure_ascii=False, separators=(",", ":"))
        with self._lock:
            try:
                self._out.write(data + "\n")
                self._out.flush()
            except (BrokenPipeError, ValueError, OSError) as exc:
                log.warning("cannot write to the client: %s", exc)
