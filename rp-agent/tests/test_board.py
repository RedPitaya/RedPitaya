"""MockTransport, the board context with its describe cache, rp_board_info and rp_help."""

from __future__ import annotations

import json
import threading

import pytest

from rp_agent.core import errors
from rp_agent.core.cancel import CancelToken
from rp_agent.core.safety import BOARD_TOOLS
from rp_agent.drivers.board import Boards, DescribeCache
from rp_agent.mock.transport import MockTransport

MODELS = ["STEM_125_14_v1_1", "STEM_125_14_Z7020_4IN_v1_0", "STEM_250_12_v1_1"]


# --- MockTransport ------------------------------------------------------------------------------

def test_mock_profiles_follow_the_model(golden):
    t = MockTransport(golden, "STEM_250_12_v1_1")
    env = errors.parse_envelope(t.run("rp30", "profiles", []).stdout)
    assert env["ok"] and env["result"]["board"]["model_id"] == 12  # STEM_250_12_v1_1
    assert env["result"]["fast_adc"]["rate_hz"] == 250_000_000


def test_mock_unknown_model(golden):
    with pytest.raises(ValueError):
        MockTransport(golden, "STEM_999")
    with pytest.raises(ValueError):
        MockTransport(golden, "STEM_125_14_v1_1", {"rp-acquire": "explode"})


def test_mock_no_dac_is_unsupported(golden):
    t = MockTransport(golden, "STEM_125_14_Z7020_4IN_v1_0")
    r = t.run("rp30", "rp-generate", ["--set"])
    o = errors.outcome("rp-generate", r.exit_code, r.stdout, r.stderr)
    assert r.exit_code == 7 and o.structured["error"]["name"] == "E_UNSUPPORTED"


@pytest.mark.parametrize("scenario,name", [("busy", "E_BUSY"), ("timeout", "E_TIMEOUT"), ("hw", "E_HW"),
                                           ("no_envelope", "E_TRANSPORT"), ("ssh255", "E_TRANSPORT"),
                                           ("missing", "E_TRANSPORT")])
def test_mock_scenarios(golden, scenario, name):
    t = MockTransport(golden, "STEM_125_14_v1_1", {"rp-acquire": scenario})
    r = t.run("rp30", "rp-acquire", [])
    o = errors.outcome("rp-acquire", r.exit_code, r.stdout, r.stderr)
    assert o.is_error and o.structured["error"]["name"] == name


def test_mock_slow_cancel(golden):
    t = MockTransport(golden, "STEM_125_14_v1_1", {"rp-acquire": "slow"})
    tok = CancelToken()
    threading.Timer(0.2, tok.cancel).start()
    r = t.run("rp30", "rp-acquire", [], cancel=tok)
    assert r.exit_code == 130 and r.cancelled
    r = t.run("rp30", "rp-acquire", [], timeout_s=0.2)
    assert r.exit_code == 130 and r.timed_out


def test_mock_envelopes_are_valid(golden):
    # the envelope schema of rp-cli, checked by its own keys (no jsonschema needed)
    schema = json.loads((golden.root.parents[2] / "rp-api/api-cli/schema/envelope.schema.json").read_text())
    t = MockTransport(golden, "STEM_125_14_v1_1")
    for tool in BOARD_TOOLS:
        env = errors.parse_envelope(t.run("rp30", tool, []).stdout)
        assert env is not None, tool
        assert set(schema["required"]) <= set(env) <= set(schema["properties"])
        assert ("result" in env) == env["ok"]


# --- Boards and the cache -----------------------------------------------------------------------

def test_connect_and_cache(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    boards = Boards(t, golden, DescribeCache(tmp_path))
    b = boards.connect("rp30")
    assert b.model_enum == "STEM_125_14_v1_1" and b.ecosystem == "mock-0.0" and b.cache == "miss"
    assert set(b.describes) == set(BOARD_TOOLS) and not b.missing
    assert (tmp_path / "STEM_125_14_v1_1" / "mock-0.0" / "_index.json").is_file()
    assert t.describe_calls == 1

    b2 = Boards(t, golden, DescribeCache(tmp_path)).connect("rp31")
    assert b2.cache == "hit" and t.describe_calls == 1 and b2.describes == b.describes

    b3 = boards.connect("rp30", refresh=True)
    assert b3.cache == "miss" and t.describe_calls == 2


def test_cache_key_has_the_ecosystem(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    Boards(t, golden, DescribeCache(tmp_path)).connect("rp30")
    t.ecosystem = "3.05-999"
    b = Boards(t, golden, DescribeCache(tmp_path)).connect("rp30")
    assert b.cache == "miss" and t.describe_calls == 2
    assert (tmp_path / "STEM_125_14_v1_1" / "3.05-999").is_dir()


def test_cache_off_without_version(golden, tmp_path, monkeypatch):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    monkeypatch.setattr(t, "read_text", lambda *a, **k: None)
    b = Boards(t, golden, DescribeCache(tmp_path)).connect("rp30")
    assert b.cache == "off" and b.ecosystem is None and any("version.txt" in w for w in b.warnings)
    assert not any(tmp_path.iterdir())


def test_user_defined_profile_changes_the_key(golden, tmp_path):
    from rp_agent.drivers.board import _variant
    assert _variant({"user_defined": {"fast_adc_rate": {"overridden": False, "default_hz": 1}}}) is None
    v = _variant({"user_defined": {"fast_adc_rate": {"overridden": True, "default_hz": 1}}})
    assert v and len(v) == 8


def test_missing_tools_are_unavailable(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1", {"rp-la": "missing"})
    b = Boards(t, golden, DescribeCache(None)).connect("rp30")
    info = b.summary()
    assert info["tools"]["rp-la"]["available"] is False
    assert "update the ecosystem" in info["tools"]["rp-la"]["reason"]
    assert info["tools"]["rp-acquire"]["available"] is True
    assert "write" not in info["tools"]["monitor"]["actions"]


# --- the MCP tools ------------------------------------------------------------------------------

@pytest.mark.parametrize("model", MODELS)
def test_rp_board_info(mock_harness, model):
    h = mock_harness(model)
    res = h.call("rp_board_info", {"board": "rp30"})["result"]
    assert res["isError"] is False
    sc = res["structuredContent"]
    assert sc["model"]["enum"] == model and sc["facts"]["model_enum"] == model
    assert sc["status"] is not None
    assert "15/15 tools" in res["content"][0]["text"]


def test_rp_board_info_errors(mock_harness):
    h = mock_harness(scenarios={"profiles": "ssh255"})
    res = h.call("rp_board_info", {"board": "rp30"})["result"]
    assert res["isError"] and res["structuredContent"]["error"]["name"] == "E_TRANSPORT"
    h = mock_harness(scenarios={"profiles": "busy"})
    res = h.call("rp_board_info", {"board": "rp30"})["result"]
    assert res["isError"] and res["structuredContent"]["server"]["retryable"] is True


def test_rp_help_baseline_and_board(mock_harness):
    h = mock_harness("STEM_250_12_v1_1")
    res = h.call("rp_help", {"tool": "rp-generate"})["result"]["structuredContent"]
    assert res["source"] == "baseline" and res["model"]["name"] == "STEMlab 125-14 v1.1"
    assert "note" in res
    h.call("rp_board_info", {"board": "rp30"}, req_id=2)
    res = h.call("rp_help", {"tool": "rp-generate"}, req_id=3)["result"]["structuredContent"]
    assert res["source"] == "board" and "250" in res["model"]["name"]
    res = h.call("rp_help", {"tool": "rp-generate", "board": "rp30", "action": "stop"}, req_id=4)["result"]
    assert [a["name"] for a in res["structuredContent"]["actions"]] == ["stop"]


def test_rp_help_hides_destructive(mock_harness):
    h = mock_harness()
    res = h.call("rp_help", {"tool": "calib"})["result"]["structuredContent"]
    names = {a["name"] for a in res["actions"]}
    assert names == {"read", "backup", "backup_info"}
    assert all("--write" not in e["args"] and "--yes" not in e["args"] for e in res["examples"])
    assert "yes" not in res["input_schema"]["properties"]


def test_rp_help_errors(mock_harness):
    h = mock_harness()
    r = h.call("rp_help", {"tool": "rp-acquire", "board": "nope"})["result"]
    assert r["isError"] and "rp_board_info" in r["structuredContent"]["error"]["remedy"]
    r = h.call("rp_help", {"tool": "calib", "action": "write"}, req_id=2)["result"]
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_PARAM"
    r = h.call("rp_help", {"tool": "updater"}, req_id=3)["result"]
    assert r["isError"]  # not in the whitelist: the schema enum refuses it


def test_rp_help_tool_missing_on_board(mock_harness):
    h = mock_harness(scenarios={"rp-la": "missing"})
    h.call("rp_board_info", {"board": "rp30"})
    r = h.call("rp_help", {"tool": "rp-la", "board": "rp30"}, req_id=2)["result"]
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_UNSUPPORTED"


REAL_VERSION_TXT = ("##############################################################################\n"
                    "# Red Pitaya GNU/Linux Ecosystem\n"
                    "# Version: 3.04-7b72686cc\n"
                    "# Build: 918\n"
                    "# Branch: dev\n"
                    "##############################################################################\n")


def test_version_file_banner():
    from rp_agent.drivers.board import parse_version_file
    assert parse_version_file(REAL_VERSION_TXT) == "3.04-7b72686cc-b918"
    assert parse_version_file("2.05-37\n") == "2.05-37"
    assert parse_version_file("#####\n# nothing\n") is None
    assert parse_version_file(None) is None


def test_cache_key_uses_the_parsed_version(golden, tmp_path, monkeypatch):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    monkeypatch.setattr(t, "read_text", lambda *a, **k: REAL_VERSION_TXT)
    b = Boards(t, golden, DescribeCache(tmp_path)).connect("rp30")
    assert b.ecosystem == "3.04-7b72686cc-b918"
    assert (tmp_path / "STEM_125_14_v1_1" / "3.04-7b72686cc-b918" / "_index.json").is_file()
