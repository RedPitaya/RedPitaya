"""Table 3.6: exit code + envelope -> MCP result."""

from __future__ import annotations

import json

import pytest

from rp_agent.core import errors


def env_line(code: int, name: str, details=None, warnings=None, ok=False, tool="rp-acquire") -> str:
    env = {"schema": "rp-cli/1", "tool": tool, "ok": ok, "warnings": warnings or [], "elapsed_s": 0.01}
    if ok:
        env["result"] = {"x": 1}
    else:
        env["error"] = {"code": code, "name": name, "message": f"msg {name}", "remedy": f"fix {name}",
                        "details": details or {}}
    return "some text output\n" + json.dumps(env) + "\n"


def test_ok_without_warnings():
    o = errors.outcome("rp-acquire", 0, env_line(0, "OK", ok=True), "")
    assert not o.is_error and o.text == "OK" and o.structured["result"] == {"x": 1}
    assert o.structured["server"]["exit_code"] == 0


def test_ok_with_warnings():
    w = [{"message": "deprecated --foo", "details": {}}, {"message": "clipped", "details": {}}]
    o = errors.outcome("rp-acquire", 0, env_line(0, "OK", ok=True, warnings=w), "")
    assert not o.is_error and o.text == "OK, 2 warnings: deprecated --foo; clipped"


@pytest.mark.parametrize("code,name", [(2, "E_PARAM"), (3, "E_RANGE")])
def test_param_range(code, name):
    o = errors.outcome("rp-generate", code, env_line(code, name, {"range": {"min": 0, "max": 1}}), "",
                       mcp_tool="rp_gen_set")
    s = o.structured["server"]
    assert o.is_error and s["range"] == [0, 1] and s["hint"] == "see rp_help tool=rp_gen_set"
    assert o.text.startswith(f"{name}: msg {name} Remedy: fix {name}")


@pytest.mark.parametrize("holder,retry", [("tool", True), ("lease", True), ("web_app", False), ("service", False)])
def test_busy(holder, retry):
    o = errors.outcome("rp-acquire", 4, env_line(4, "E_BUSY", {"holder": holder}), "")
    assert o.is_error and o.structured["server"]["retryable"] is retry
    assert "Remedy: fix E_BUSY" in o.text


def test_timeout_hint():
    o = errors.outcome("rp-acquire", 5, env_line(5, "E_TIMEOUT"), "")
    assert o.is_error and "trigger" in o.structured["server"]["hint"]


@pytest.mark.parametrize("code,name", [(6, "E_HW"), (7, "E_UNSUPPORTED"), (8, "E_INCOMPLETE")])
def test_hw_unsupported_incomplete(code, name):
    o = errors.outcome("rp-acquire", code, env_line(code, name), "")
    assert o.is_error and o.structured["error"]["name"] == name
    assert o.structured["server"].get("partial") is (True if code == 8 else None)


@pytest.mark.parametrize("code,name", [(1, "E_GENERIC"), (9, "E_INTERNAL"), (10, "E_IO")])
def test_report(code, name):
    o = errors.outcome("rp-acquire", code, env_line(code, name), "trace here")
    assert o.is_error and o.structured["server"]["report"] is True
    assert o.structured["server"]["stderr"] == "trace here"


@pytest.mark.parametrize("cancelled,timed_out,word", [(True, False, "client"), (False, True, "timeout"),
                                                       (False, False, "board")])
def test_interrupted(cancelled, timed_out, word):
    o = errors.outcome("rp-acquire", 130, env_line(130, "E_INTERRUPTED"), "", cancelled=cancelled, timed_out=timed_out)
    assert o.is_error and word in o.structured["server"]["hint"]


def test_no_envelope_is_transport():
    o = errors.outcome("rp-acquire", 139, "garbage\n{broken", "Segmentation fault")
    e = o.structured["error"]
    assert o.is_error and e["code"] == errors.E_TRANSPORT and e["name"] == "E_TRANSPORT"
    assert e["details"]["stderr"] == "Segmentation fault" and e["details"]["source"] == "server"


def test_ssh_255():
    o = errors.outcome("profiles", 255, "", "Permission denied (publickey).")
    assert o.structured["error"]["name"] == "E_TRANSPORT"
    assert "ssh -G" in o.structured["error"]["remedy"]


def test_missing_tool_127():
    o = errors.outcome("rp-la", 127, "", "env: 'rp-la': No such file or directory")
    assert "not on the board" in o.structured["error"]["message"]


def test_cancel_without_envelope_is_interrupted():
    o = errors.outcome("rp-acquire", -15, "", "", cancelled=True)
    assert o.structured["error"]["name"] == "E_INTERRUPTED"


def test_last_envelope_wins_and_other_json_is_skipped():
    out = '{"schema":"other"}\n' + env_line(0, "OK", ok=True) + "\n\n"
    assert errors.parse_envelope(out)["ok"] is True
    assert errors.parse_envelope('{"a":1}\n') is None


def test_stderr_is_cut():
    o = errors.outcome("x", 1, "", "e" * 10000)
    assert len(o.structured["error"]["details"]["stderr"]) < 4200
