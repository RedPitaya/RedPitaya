"""The generated board tools on the mock: generator, capture, measure, limits, leases, files."""

from __future__ import annotations

import json

import pytest

from rp_agent.core import config as cfg
from rp_agent.drivers.transport import inside_run_dir, remote_run_dir
from rp_agent.mock import signals


def call(h, name, args, rid=1):
    return h.call(name, args, req_id=rid)["result"]


def test_gen_then_capture_loopback(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path / "runs")
    r = call(h, "rp_gen_set", {"board": "rp30", "channel": "2", "freq": 5000, "amplitude_vpp": 0.8, "wave": "square"})
    assert not r["isError"], r
    ch2 = [c for c in r["structuredContent"]["result"]["channels"] if c["channel"] == 2][0]
    assert ch2["state"] == "on" and ch2["amplitude_vpp"] == 0.8
    st = call(h, "rp_gen_status", {"board": "rp30"}, 2)["structuredContent"]["result"]["channels"]
    assert [c["state"] for c in st] == ["unknown", "on"]

    cap = call(h, "rp_acq_capture", {"board": "rp30", "decimation": 16, "format": "bin"}, 3)
    assert not cap["isError"], cap
    sc = cap["structuredContent"]
    chans = {c["channel"]: c for c in sc["result"]["channels"]}
    assert chans[2]["frequency_hz"] == pytest.approx(5000, rel=0.01)
    assert chans[2]["peak_to_peak_v"] == pytest.approx(0.8, rel=0.05)
    assert chans[1]["peak_to_peak_v"] < 0.05
    f = sc["run"]["files"][0]
    assert f["verified"] and f["name"] == "capture.bin"
    data = signals.read_bin(open(f["path"], "rb").read())
    assert sorted(data["channels"]) == [1, 2] and len(data["channels"][2]) == 16384
    doc = json.loads((tmp_path / "runs" / sc["run"]["id"] / "result.json").read_text())
    assert doc["schema"] == "rp-agent-run/1" and doc["files"][0]["verified"]
    assert doc["argv"][:3] == ["rp-acquire", "--json", "--capture"]
    assert any(a.startswith("--out=/tmp/rp-agent/") for a in doc["argv"]) and "--sha256" in doc["argv"]
    assert doc["verdict"]["verdict"] == "inconclusive"
    assert doc["board"]["model_enum"] == "STEM_125_14_v1_1"
    # the run directory on the board is removed
    assert not h.transport.files and not h.transport.dirs


def test_capture_csv(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    r = call(h, "rp_acq_capture", {"board": "rp30", "format": "csv", "samples": 1000, "channel": ["1"]})
    f = r["structuredContent"]["run"]["files"][0]
    assert f["verified"] and open(f["path"]).readline().strip() == "time_s,ch1_v"


def test_corrupt_copy_is_an_error(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path, scenarios={"rp-acquire": "corrupt"})
    r = call(h, "rp_acq_capture", {"board": "rp30", "samples": 1000})
    assert r["isError"] and r["structuredContent"]["run"]["files"][0]["verified"] is False
    assert "Copy check failed" in r["content"][0]["text"]


def test_measure_response(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    r = call(h, "rp_measure_response", {"board": "rp30", "freq": 10000, "amplitude_vpp": 1.0, "input": ["1"]})
    assert not r["isError"], r
    inp = r["structuredContent"]["result"]["inputs"][0]
    assert inp["gain"] == pytest.approx(1.0, rel=0.05) and inp["frequency_hz"] == pytest.approx(10000, rel=0.01)
    assert r["structuredContent"]["run"]["files"][0]["verified"]
    # the stimulus is not kept
    assert not h.transport.gen


def test_amplitude_limits(mock_harness):
    h = mock_harness()
    r = call(h, "rp_gen_set", {"board": "rp30", "channel": "1", "amplitude_vpp": 1.8, "offset": 0.2})
    assert r["isError"]
    e = r["structuredContent"]["error"]
    assert e["name"] == "E_RANGE" and e["details"]["source"] == "server_limit" and e["details"]["limit_v"] == 1.0
    assert not h.transport.gen  # nothing reached the board


def test_board_limit_from_config(mock_harness):
    c = cfg.Config()
    c.boards["rp30"] = cfg.BoardConfig("rp30", amplitude_v=0.25)
    h = mock_harness(config=c)
    assert call(h, "rp_gen_set", {"board": "rp30", "amplitude_vpp": 0.4})["isError"] is False
    r = call(h, "rp_gen_set", {"board": "rp30", "amplitude_vpp": 0.6}, 2)
    assert r["isError"] and r["structuredContent"]["error"]["details"]["limit_v"] == 0.25


def test_model_range_is_checked_on_the_host(mock_harness):
    h = mock_harness("STEM_125_14_v1_1")
    r = call(h, "rp_gen_set", {"board": "rp30", "freq": 1e9, "amplitude_vpp": 0.1})
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_RANGE"
    assert "freq" in r["structuredContent"]["error"]["message"]


def test_mock_checks_ranges_like_the_tool(golden):
    from rp_agent.core import errors
    from rp_agent.mock.transport import MockTransport
    t = MockTransport(golden, "STEM_125_14_v1_1")
    r = t.run("rp30", "rp-generate", ["--set", "--freq=1e9"])
    o = errors.outcome("rp-generate", r.exit_code, r.stdout, r.stderr)
    assert r.exit_code == 3 and o.structured["server"]["range"] == [0, 62500000]
    r = t.run("rp30", "rp-generate", ["--set", "--bogus"])
    assert r.exit_code == 2


def test_require_lease(mock_harness, tmp_path):
    c = cfg.Config(require_lease=True)
    h = mock_harness(config=c)
    r = call(h, "rp_gen_set", {"board": "rp30", "amplitude_vpp": 0.1})
    assert r["isError"] and "rp_lock" in r["structuredContent"]["error"]["remedy"]
    assert call(h, "rp_gen_status", {"board": "rp30"}, 2)["isError"] is False  # read: no lease needed
    assert call(h, "rp_lock", {"board": "rp30"}, 3)["isError"] is False
    assert call(h, "rp_gen_set", {"board": "rp30", "amplitude_vpp": 0.1}, 4)["isError"] is False
    tok = h.transport.calls[-1][3]["RP_LEASE_TOKEN"]
    assert tok == h.transport.lease["token"]


def test_foreign_lease_blocks_configure(mock_harness):
    h = mock_harness(scenarios={"lease": "leased"})
    r = call(h, "rp_gen_set", {"board": "rp30", "amplitude_vpp": 0.1})
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_BUSY"
    assert r["structuredContent"]["server"]["retryable"] is True
    lock = call(h, "rp_lock", {"board": "rp30"}, 2)
    assert lock["isError"] and lock["structuredContent"]["error"]["details"]["holder"] == "lease"


def test_status(mock_harness):
    h = mock_harness()
    h.transport.streaming_state = '{"state":"idle"}'
    r = call(h, "rp_status", {"board": "rp30"})["structuredContent"]
    assert r["own_lease"]["held"] is False and any("rp_lock" in x for x in r["hints"])
    assert r["streaming"] == {"state": "idle"} and r["board_check"]["free"] is True
    call(h, "rp_lock", {"board": "rp30"}, 2)
    r = call(h, "rp_status", {"board": "rp30"}, 3)["structuredContent"]
    assert r["own_lease"]["held"] and r["status"]["lease"]["yours"] is True and r["lease"]["leased"] is True


def test_unsupported_on_4in(mock_harness, tmp_path):
    h = mock_harness("STEM_125_14_Z7020_4IN_v1_0", runs_root=tmp_path)
    r = call(h, "rp_gen_set", {"board": "rp30", "amplitude_vpp": 0.1})
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_UNSUPPORTED"
    assert r["structuredContent"]["run"]["id"]  # the failed run is recorded too


def test_cancelled_capture(mock_harness, tmp_path):
    import threading

    from rp_agent.core.cancel import CancelToken
    from rp_agent.mcp.server import CallContext
    from rp_agent.drivers.tools import SPEC_BY_NAME

    h = mock_harness(runs_root=tmp_path, scenarios={"rp-acquire": "slow"})
    tok = CancelToken()
    threading.Timer(0.2, tok.cancel).start()
    r = h.tools.call_board_tool(SPEC_BY_NAME["rp_acq_capture"], {"board": "rp30"}, CallContext(1, tok, h.server))
    assert r.is_error and r.structured["error"]["name"] == "E_INTERRUPTED"
    assert "client" in r.structured["server"]["hint"]


def test_files_outside_the_run_dir_are_not_copied():
    rid = "20261210-120000-rp30-rp_acq_capture-abcd"
    assert inside_run_dir(f"/tmp/rp-agent/{rid}/capture.bin", rid)
    assert not inside_run_dir("/etc/shadow", rid)
    assert not inside_run_dir(f"/tmp/rp-agent/{rid}/../x", rid)
    assert not inside_run_dir(f"/tmp/rp-agent/{rid}/sub/x", rid)
    with pytest.raises(ValueError):
        remote_run_dir("../x")


def test_bin_roundtrip():
    w = signals.Wave("sine", 1000, 0.5)
    v = signals.samples(w, 4096, 125e6 / 64, 1.0, noise_v=0)
    blob = signals.write_bin({1: v}, 125e6 / 64, 125_000_000, 64, 14, 1.0)
    back = signals.read_bin(blob)
    assert back["rate_hz"] == pytest.approx(125e6 / 64)
    assert max(abs(a - b) for a, b in zip(v, back["channels"][1])) < 1e-3
    assert len(blob) % 8 == 0



def test_amplitude_names_say_the_unit(mock_harness):
    h = mock_harness()
    assert call(h, "rp_board_info", {"board": "rp30"})["isError"] is False
    tools = {t["name"]: t for t in (x.to_json() for x in h.server.tools())}
    for name, prop in (("rp_gen_set", "amplitude_vpp"), ("rp_measure_response", "amplitude_vpp"),
                       ("rp_bode", "amplitude_peak_v")):
        props = tools[name]["inputSchema"]["properties"]
        assert prop in props and "amplitude" not in props, (name, sorted(props))
    r = call(h, "rp_gen_set", {"board": "rp30", "amplitude": 0.5}, 2)
    assert r["isError"] and "amplitude" in json.dumps(r["structuredContent"])
    r = call(h, "rp_gen_set", {"board": "rp30", "amplitude_vpp": 0.5}, 3)
    assert r["isError"] is False and r["structuredContent"]["result"]["channels"][0]["amplitude_vpp"] == 0.5
