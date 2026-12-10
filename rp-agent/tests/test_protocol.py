"""The JSON-RPC/MCP layer on the exchanges of tests/exchanges and on edge cases."""

from __future__ import annotations

import json
import threading
from pathlib import Path

import pytest

from conftest import Harness
from rp_agent.core.cancel import CancelToken
from rp_agent.mcp.server import SUPPORTED_PROTOCOL_VERSIONS, Server, ToolResult

EXCHANGES = sorted((Path(__file__).parent / "exchanges").glob("*.jsonl"))


def matches(expected, actual) -> bool:
    if expected == "<any>":
        return True
    if isinstance(expected, dict):
        return isinstance(actual, dict) and all(k in actual and matches(v, actual[k]) for k, v in expected.items())
    if isinstance(expected, list):
        return isinstance(actual, list) and len(expected) == len(actual) and all(
            matches(e, a) for e, a in zip(expected, actual))
    return expected == actual


def key(msg):
    if isinstance(msg, list):
        return ("batch", tuple(sorted(str(m.get("id")) for m in msg)))
    return ("id", json.dumps(msg.get("id")))


@pytest.mark.parametrize("path", EXCHANGES, ids=[p.stem for p in EXCHANGES])
def test_exchange(path, mock_harness):
    h = mock_harness()
    expected = []
    for line in path.read_text().splitlines():
        if not line.strip():
            continue
        item = json.loads(line)
        if "c" in item:
            h.send(item["c"])
        else:
            expected.append(item["s"])
    got = h.finish()
    assert len(got) == len(expected), got
    by_key: dict = {}
    for msg in got:
        by_key.setdefault(key(msg), []).append(msg)
    for exp in expected:
        cands = by_key.get(key(exp), [])
        assert any(matches(exp, c) for c in cands), f"expected {exp}\n got {cands}"


def test_versions_are_known():
    assert SUPPORTED_PROTOCOL_VERSIONS[0] >= "2025-06-18"
    assert "2025-03-26" in SUPPORTED_PROTOCOL_VERSIONS


def _slow_server():
    server = Server()
    started = threading.Event()

    def slow(args, ctx):
        started.set()
        ctx.cancel.wait(10)
        return ToolResult("stopped" if ctx.cancel.cancelled else "done", {"cancelled": ctx.cancel.cancelled})

    server.register_tool("slow", "waits", {"type": "object", "properties": {}}, slow)
    return server, started


def test_cancel_stops_the_call_and_sends_no_answer():
    server, started = _slow_server()
    h = Harness(server)
    h.send({"jsonrpc": "2.0", "id": 7, "method": "tools/call", "params": {"name": "slow", "arguments": {}}})
    assert started.wait(5)
    h.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 7, "reason": "user"}})
    assert h.finish() == []


def test_shutdown_cancels_after_grace_and_still_answers():
    server, started = _slow_server()
    h = Harness(server)
    h.send({"jsonrpc": "2.0", "id": 8, "method": "tools/call", "params": {"name": "slow", "arguments": {}}})
    assert started.wait(5)
    server.shutdown(grace_s=0.1)
    out = h.channel.out
    assert len(out) == 1 and out[0]["id"] == 8
    assert out[0]["result"]["structuredContent"] == {"cancelled": True}


def test_cancel_of_unknown_request_is_ignored():
    h = Harness(Server())
    h.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 123}})
    assert h.finish() == []


def test_duplicate_running_id_is_refused():
    server, started = _slow_server()
    h = Harness(server)
    call = {"jsonrpc": "2.0", "id": "x", "method": "tools/call", "params": {"name": "slow", "arguments": {}}}
    h.send(call)
    assert started.wait(5)
    h.send(call)
    h.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": "x"}})
    out = h.finish()
    assert len(out) == 1 and out[0]["error"]["code"] == -32600


def test_handler_exception_is_a_tool_error():
    server = Server()

    def boom(args, ctx):
        raise RuntimeError("kaputt")

    server.register_tool("boom", "fails", {"type": "object"}, boom)
    h = Harness(server)
    ans = h.call("boom", {})
    res = ans["result"]
    assert res["isError"] is True
    assert res["structuredContent"]["error"]["name"] == "E_INTERNAL"
    assert "kaputt" in res["content"][0]["text"]


def test_text_carries_the_structured_json():
    r = ToolResult("OK", {"a": 1}).to_json()
    assert r["content"][0]["text"] == 'OK\n{"a":1}'
    assert ToolResult("OK", {"a": 1}).to_json(full_text=False)["content"][0]["text"] == "OK"


def test_tools_list_shape(mock_harness):
    h = mock_harness()
    h.send({"jsonrpc": "2.0", "id": 1, "method": "tools/list"})
    tools = h.finish()[0]["result"]["tools"]
    names = {t["name"] for t in tools}
    assert names == {"rp_discover", "rp_board_info", "rp_status", "rp_lock", "rp_release", "rp_runs", "rp_help",
                     "rp_gen_set", "rp_gen_stop", "rp_gen_status", "rp_acq_capture", "rp_measure_response",
                     "rp_dio_set", "rp_dio_get", "rp_la_capture", "rp_bode", "rp_spectrum", "rp_lcr",
                     "rp_board_read", "rp_stream_client", "rp_stream_status", "rp_measure", "rp_compare"}
    assert len(names) == 23  # design 3.5: 22 names + rp_dio split in two
    for t in tools:
        assert t["inputSchema"]["type"] == "object"
        assert "annotations" in t


def test_list_changed_notification(mock_harness):
    h = mock_harness()
    h.server.tools_changed()  # before initialize: nothing
    h.send({"jsonrpc": "2.0", "id": 1, "method": "initialize",
            "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "t"}}})
    h.server.tools_changed()
    out = h.finish()
    assert out[-1] == {"jsonrpc": "2.0", "method": "notifications/tools/list_changed"}
    assert len(out) == 2


def test_cancel_token_callbacks():
    t = CancelToken()
    hits = []
    t.on_cancel(lambda: hits.append(1))
    t.cancel("r")
    t.cancel("again")
    t.on_cancel(lambda: hits.append(2))
    assert hits == [1, 2] and t.reason == "r"
