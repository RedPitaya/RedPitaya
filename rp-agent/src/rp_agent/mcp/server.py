"""A minimal MCP server (stdio): initialize, ping, tools/list, tools/call, notifications/cancelled.

Tools are registered with Server.register_tool(). A tool error (a board tool that failed, wrong
arguments) is a result with isError: true and the rp-cli/1 envelope in structuredContent, never a
JSON-RPC error; JSON-RPC errors are for the protocol only (unknown method, bad params of a method,
unknown tool).
"""

from __future__ import annotations

import json
import logging
import threading
import time
import traceback
from dataclasses import dataclass, field
from typing import Any, Callable

from rp_agent import __version__
from rp_agent.core import errors
from rp_agent.core.cancel import CancelToken
from rp_agent.mcp import jsonrpc
from rp_agent.mcp.jsonrpc import RpcError, StdioChannel
from rp_agent.mcp.schema import coerce, validate

log = logging.getLogger("rp_agent.server")

# Newest first; the answer to initialize is the client's version if it is here, else the first.
SUPPORTED_PROTOCOL_VERSIONS = ("2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05")

INSTRUCTIONS = (
    "Red Pitaya boards through their console tools. Order of work: rp_board_info board=<ssh alias> "
    "first (model, versions, which tools the board has; the ranges of the tools follow the model), "
    "rp_help tool=<name> for the options and examples of a tool. Errors carry message and remedy "
    "from the board: follow the remedy. Destructive actions (EEPROM writes, updates, reboots) are "
    "not offered."
)


@dataclass
class ToolResult:
    text: str
    structured: dict | None = None
    is_error: bool = False

    def to_json(self, full_text: bool = True) -> dict:
        text = self.text
        if full_text and self.structured is not None:
            # Clients that only show `content` to the model still get the data.
            text = f"{text}\n{json.dumps(self.structured, ensure_ascii=False, separators=(',', ':'))}"
        out: dict = {"content": [{"type": "text", "text": text}], "isError": self.is_error}
        if self.structured is not None:
            out["structuredContent"] = self.structured
        return out


@dataclass
class CallContext:
    request_id: Any
    cancel: CancelToken
    server: "Server"
    progress_token: Any = None


Handler = Callable[[dict, CallContext], ToolResult]


@dataclass
class Tool:
    name: str
    description: str
    input_schema: dict
    handler: Handler
    output_schema: dict | None = None
    annotations: dict | None = None
    title: str | None = None

    def to_json(self) -> dict:
        out: dict = {"name": self.name, "description": self.description, "inputSchema": self.input_schema}
        if self.title:
            out["title"] = self.title
        if self.output_schema is not None:
            out["outputSchema"] = self.output_schema
        if self.annotations:
            out["annotations"] = self.annotations
        return out


@dataclass
class _Inflight:
    token: CancelToken
    thread: threading.Thread | None = None
    by_client: bool = False


class Server:
    def __init__(self, name: str = "rp-agent-mcp", version: str = __version__,
                 instructions: str = INSTRUCTIONS, full_text: bool = True):
        self.name = name
        self.version = version
        self.instructions = instructions
        self.full_text = full_text
        self.client_info: dict = {}
        self.client_capabilities: dict = {}
        self.protocol_version: str | None = None
        self._tools: dict[str, Tool] = {}
        self._tools_lock = threading.Lock()
        self._inflight: dict[Any, _Inflight] = {}
        self._inflight_lock = threading.Lock()
        self._channel: StdioChannel | None = None
        self.on_shutdown: list[Callable[[], None]] = []

    # --- tools -------------------------------------------------------------------------------

    def register_tool(self, name: str, description: str, input_schema: dict, handler: Handler,
                      output_schema: dict | None = None, annotations: dict | None = None,
                      title: str | None = None) -> Tool:
        tool = Tool(name, description, input_schema, handler, output_schema, annotations, title)
        with self._tools_lock:
            self._tools[name] = tool
        return tool

    def unregister_tool(self, name: str) -> None:
        with self._tools_lock:
            self._tools.pop(name, None)

    def tools(self) -> list[Tool]:
        with self._tools_lock:
            return list(self._tools.values())

    def tools_changed(self) -> None:
        """Tell the client to read tools/list again (schemas of a new board model)."""
        if self.protocol_version is not None:
            self.notify("notifications/tools/list_changed")

    def notify(self, method: str, params: dict | None = None) -> None:
        if self._channel is not None:
            self._channel.write(jsonrpc.notification(method, params))

    # --- main loop ---------------------------------------------------------------------------

    def serve(self, channel: StdioChannel) -> None:
        """Serve until EOF of the input; then let running calls end (shutdown) and return."""
        self._channel = channel
        while True:
            line = channel.read()
            if line is None:
                break
            self.handle_line(line)
        log.info("end of input: stopping")
        self.shutdown()

    def wait_idle(self, timeout_s: float = 30.0) -> bool:
        """Wait until no tools/call runs (tests, orderly stops)."""
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            with self._inflight_lock:
                threads = [i.thread for i in self._inflight.values() if i.thread is not None]
            if not threads:
                return True
            for t in threads:
                t.join(max(0.0, deadline - time.monotonic()))
        return False

    def shutdown(self, grace_s: float = 5.0, wait_s: float = 10.0) -> None:
        """Let running calls end for `grace_s` (their answers still go out), then cancel the rest."""
        with self._inflight_lock:
            pending = list(self._inflight.values())
        deadline = time.monotonic() + grace_s
        for item in pending:
            if item.thread is not None:
                item.thread.join(max(0.0, deadline - time.monotonic()))
        for item in pending:
            item.token.cancel("server shutdown")
        deadline = time.monotonic() + wait_s
        for item in pending:
            if item.thread is not None:
                item.thread.join(max(0.0, deadline - time.monotonic()))
        for cb in self.on_shutdown:
            try:
                cb()
            except Exception:  # noqa: BLE001 - shutdown goes on
                log.exception("shutdown hook failed")

    def handle_line(self, line: str) -> None:
        assert self._channel is not None
        try:
            msg = json.loads(line)
        except ValueError as exc:
            self._channel.write(jsonrpc.error_response(None, RpcError(jsonrpc.PARSE_ERROR, f"Parse error: {exc}")))
            return
        if isinstance(msg, list):
            if not msg:
                self._channel.write(jsonrpc.error_response(None, RpcError(jsonrpc.INVALID_REQUEST, "Empty batch")))
                return
            answers = [a for a in (self.handle_message(m, inline=True) for m in msg) if a is not None]
            if answers:
                self._channel.write(answers)
            return
        answer = self.handle_message(msg, inline=False)
        if answer is not None:
            self._channel.write(answer)

    def handle_message(self, msg: Any, inline: bool) -> dict | None:
        """The answer to one message, or None (a notification, a response, a call run in a thread)."""
        if not isinstance(msg, dict) or msg.get("jsonrpc") != "2.0":
            return jsonrpc.error_response(_safe_id(msg), RpcError(jsonrpc.INVALID_REQUEST, "Invalid Request"))
        if "method" not in msg:
            # A response to a request of ours: we send none, so ignore it.
            return None
        method = msg["method"]
        params = msg.get("params", {})
        if not isinstance(method, str) or (params is not None and not isinstance(params, dict)):
            return jsonrpc.error_response(_safe_id(msg), RpcError(jsonrpc.INVALID_REQUEST, "Invalid Request"))
        params = params or {}
        if "id" not in msg:
            self._handle_notification(method, params)
            return None
        req_id = msg["id"]
        if not jsonrpc.is_valid_id(req_id):
            return jsonrpc.error_response(None, RpcError(jsonrpc.INVALID_REQUEST, "The id must be a string or an integer"))

        if method == "tools/call" and not inline:
            try:
                tool, args = self._resolve_call(params)
            except RpcError as err:
                return jsonrpc.error_response(req_id, err)
            self._start_call(req_id, tool, args, params)
            return None
        try:
            return jsonrpc.response(req_id, self._dispatch(req_id, method, params))
        except RpcError as err:
            return jsonrpc.error_response(req_id, err)
        except Exception as exc:  # noqa: BLE001
            log.error("internal error in %s: %s", method, traceback.format_exc())
            return jsonrpc.error_response(req_id, RpcError(jsonrpc.INTERNAL_ERROR, f"Internal error: {exc}"))

    def _handle_notification(self, method: str, params: dict) -> None:
        if method == "notifications/cancelled":
            req_id = params.get("requestId")
            with self._inflight_lock:
                item = self._inflight.get(req_id)
            if item is not None:
                log.info("cancel request %r: %s", req_id, params.get("reason"))
                item.by_client = True
                item.token.cancel(params.get("reason") or "cancelled by the client")
            else:
                log.debug("cancel of an unknown or finished request %r", req_id)
        elif method == "notifications/initialized":
            log.info("client initialized")
        else:
            log.debug("ignored notification %s", method)

    def _dispatch(self, req_id: Any, method: str, params: dict) -> Any:
        if method == "initialize":
            return self._initialize(params)
        if method == "ping":
            return {}
        if method == "tools/list":
            return {"tools": [t.to_json() for t in self.tools()]}
        if method == "tools/call":
            tool, args = self._resolve_call(params)
            return self._run_call(req_id, tool, args, params, CancelToken()).to_json(self.full_text)
        raise RpcError(jsonrpc.METHOD_NOT_FOUND, f"Method not found: {method}")

    def _initialize(self, params: dict) -> dict:
        requested = params.get("protocolVersion")
        if not isinstance(requested, str):
            raise RpcError(jsonrpc.INVALID_PARAMS, "initialize needs protocolVersion")
        version = requested if requested in SUPPORTED_PROTOCOL_VERSIONS else SUPPORTED_PROTOCOL_VERSIONS[0]
        self.protocol_version = version
        self.client_info = params.get("clientInfo") or {}
        self.client_capabilities = params.get("capabilities") or {}
        log.info("initialize: client %s %s, protocol %s (asked %s)", self.client_info.get("name"),
                 self.client_info.get("version"), version, requested)
        return {
            "protocolVersion": version,
            "capabilities": {"tools": {"listChanged": True}},
            "serverInfo": {"name": self.name, "version": self.version},
            "instructions": self.instructions,
        }

    # --- tools/call --------------------------------------------------------------------------

    def _resolve_call(self, params: dict) -> tuple[Tool, dict]:
        name = params.get("name")
        if not isinstance(name, str):
            raise RpcError(jsonrpc.INVALID_PARAMS, "tools/call needs name")
        args = params.get("arguments", {})
        if args is None:
            args = {}
        if not isinstance(args, dict):
            raise RpcError(jsonrpc.INVALID_PARAMS, "arguments must be an object")
        with self._tools_lock:
            tool = self._tools.get(name)
        if tool is None:
            raise RpcError(jsonrpc.INVALID_PARAMS, f"Unknown tool: {name}")
        return tool, args

    def _start_call(self, req_id: Any, tool: Tool, args: dict, params: dict) -> None:
        token = CancelToken()
        item = _Inflight(token)
        with self._inflight_lock:
            if req_id in self._inflight:
                self._channel.write(jsonrpc.error_response(  # type: ignore[union-attr]
                    req_id, RpcError(jsonrpc.INVALID_REQUEST, "A request with this id is still running")))
                return
            self._inflight[req_id] = item

        def run() -> None:
            try:
                result = self._run_call(req_id, tool, args, params, token)
                if item.by_client:
                    # The client gave up on it: MCP says not to answer a cancelled request.
                    log.info("request %r cancelled: %s", req_id, result.text)
                else:
                    self._channel.write(jsonrpc.response(req_id, result.to_json(self.full_text)))  # type: ignore[union-attr]
            finally:
                with self._inflight_lock:
                    self._inflight.pop(req_id, None)

        item.thread = threading.Thread(target=run, name=f"call-{req_id}", daemon=True)
        item.thread.start()

    def _run_call(self, req_id: Any, tool: Tool, args: dict, params: dict, token: CancelToken) -> ToolResult:
        args = coerce(args, tool.input_schema)
        problems = validate(args, tool.input_schema)
        if problems:
            code = errors.E_RANGE if any("minimum" in p or "maximum" in p for p in problems) else errors.E_PARAM
            env = errors.server_error(tool.name, code, "Wrong arguments: " + "; ".join(problems),
                                      "Fix the arguments as the input schema of the tool says "
                                      f"(rp_help tool={tool.name}).", {"problems": problems})
            return ToolResult(errors.short_text(env), env, True)
        meta = params.get("_meta") or {}
        ctx = CallContext(req_id, token, self, meta.get("progressToken"))
        started = time.monotonic()
        try:
            result = tool.handler(args, ctx)
        except Exception as exc:  # noqa: BLE001 - a tool error, not a protocol error
            log.error("tool %s failed: %s", tool.name, traceback.format_exc())
            env = errors.server_error(tool.name, errors.E_INTERNAL, f"The MCP server failed: {exc}",
                                      "Report it with the server log (stderr).", {"report": True})
            result = ToolResult(errors.short_text(env), env, True)
        log.info("call %r %s: %s in %.3f s", req_id, tool.name, "error" if result.is_error else "ok",
                 time.monotonic() - started)
        return result


def _safe_id(msg: Any) -> Any:
    if isinstance(msg, dict) and jsonrpc.is_valid_id(msg.get("id")):
        return msg["id"]
    return None
