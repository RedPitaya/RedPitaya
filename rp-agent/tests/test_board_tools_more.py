"""32.6: dio, la, bode, spectrum, lcr, board_read, streaming tools, FPGA-load gate, os/calibration in runs;
coercion of numbers to strings."""

from __future__ import annotations

import json

from rp_agent.core import config as cfg
from rp_agent.drivers.transport import HTTP_PATHS
from rp_agent.mcp.schema import coerce, validate


def call(h, name, args, rid=1):
    return h.call(name, args, req_id=rid)["result"]


def schema_of(h, name):
    return next(t for t in h.server.tools() if t.name == name).input_schema


def test_coerce_numbers_to_strings():
    sch = {"type": "object", "properties": {
        "channel": {"type": "array", "items": {"type": "string", "enum": ["1", "2", "all"]}},
        "one": {"type": "string", "enum": ["1", "2"]}, "n": {"type": "number"}}}
    got = coerce({"channel": [1, 2.0], "one": 2, "n": 3, "x": 5}, sch)
    assert got == {"channel": ["1", "2"], "one": "2", "n": 3, "x": 5}
    assert validate(got, sch) == []
    assert coerce({"one": True}, sch) == {"one": True}  # booleans are not numbers here


def test_capture_accepts_integer_channels(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    r = call(h, "rp_acq_capture", {"board": "rp30", "samples": 1000, "channel": [1]})
    assert not r["isError"], r
    assert [c["channel"] for c in r["structuredContent"]["result"]["channels"]] == [1]
    r = call(h, "rp_gen_set", {"board": "rp30", "channel": 1, "freq": 1000, "amplitude_vpp": 0.5}, 2)
    assert not r["isError"], r


def test_dio_split(mock_harness):
    h = mock_harness()
    assert set(schema_of(h, "rp_dio_set")["properties"]["action"]["enum"]) == {"set", "dir", "pulse", "reset", "aout"}
    assert set(schema_of(h, "rp_dio_get")["properties"]["action"]["enum"]) == {"get", "wait", "watch", "ain"}
    r = call(h, "rp_dio_set", {"board": "rp30", "action": "set", "set_pin": ["DIO0_P=1"]})
    assert not r["isError"], r
    assert h.transport.calls[-1][1:3] == ("dio", ["--set", "DIO0_P=1"])
    r = call(h, "rp_dio_get", {"board": "rp30"}, 2)
    assert not r["isError"] and h.transport.calls[-1][2][0] == "--get"
    r = call(h, "rp_dio_get", {"board": "rp30", "action": "set"}, 3)
    assert r["isError"]


def test_la_capture_without_fpga_load(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    props = schema_of(h, "rp_la_capture")["properties"]
    assert "load_fpga" not in props and "decoded_out" not in props and "in" not in props
    assert set(props["action"]["enum"]) == {"capture", "status"}
    r = call(h, "rp_la_capture", {"board": "rp30", "load_fpga": True})
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_PARAM"
    r = call(h, "rp_la_capture", {"board": "rp30"}, 2)
    assert not r["isError"], r
    f = r["structuredContent"]["run"]["files"][0]
    assert f["verified"] and f["name"] == "la.rle"
    assert not any(c[1] == "rp-board-check" for c in h.transport.calls)
    r = call(h, "rp_la_capture", {"board": "rp30", "action": "status"}, 3)
    assert not r["isError"] and "run" not in r["structuredContent"]


def test_la_fpga_load_checks_the_board(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path, config=cfg.from_dict({"allow_fpga_load": True}))
    props = schema_of(h, "rp_la_capture")["properties"]
    assert "load_fpga" in props and "restore_fpga" in props["action"]["enum"]
    r = call(h, "rp_la_capture", {"board": "rp30", "load_fpga": True})
    assert not r["isError"], r
    tools = [c[1] for c in h.transport.calls]
    assert tools.index("rp-board-check") < len(tools) - 1 and tools[-1] == "rp-la"
    assert "--load_fpga" in h.transport.calls[-1][2]


def test_la_fpga_load_refused_when_held(mock_harness, tmp_path, monkeypatch):
    h = mock_harness(runs_root=tmp_path, config=cfg.from_dict({"allow_fpga_load": True}))
    orig = h.transport._handle

    def held(tool, d, action, v, env):
        result, w = orig(tool, d, action, v, env)
        if tool == "rp-board-check":
            result.update(free=False, holders=[{"kind": "web_app", "message": "the oscilloscope runs",
                                                "remedy": "close it", "details": {}}])
        return result, w
    monkeypatch.setattr(h.transport, "_handle", held)
    r = call(h, "rp_la_capture", {"board": "rp30", "action": "restore_fpga"})
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_BUSY"
    assert "oscilloscope" in r["structuredContent"]["error"]["message"]
    assert h.transport.calls[-1][1] == "rp-board-check"


def test_bode_peak_limit(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path, config=cfg.from_dict({"limits": {"amplitude_v": 0.6}}))
    base = {"board": "rp30", "start_freq": 100, "stop_freq": 10000}
    r = call(h, "rp_bode", {**base, "amplitude_peak_v": 0.5, "offset": 0.2})
    assert r["isError"] and r["structuredContent"]["error"]["details"]["source"] == "server_limit"
    r = call(h, "rp_bode", {**base, "amplitude_peak_v": 0.5}, 2)
    assert not r["isError"], r
    assert r["structuredContent"]["run"]["files"][0]["name"] == "bode.csv"


def test_spectrum_and_lcr_runs(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    r = call(h, "rp_spectrum", {"board": "rp30", "format": "bin_freq"})
    assert not r["isError"], r
    assert r["structuredContent"]["run"]["files"][0]["name"] == "spectrum.bin"
    r = call(h, "rp_lcr", {"board": "rp30", "freq": 1000}, 2)
    assert not r["isError"] and r["structuredContent"]["run"]["files"] == []


def test_run_has_os_and_calibration(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    info = call(h, "rp_board_info", {"board": "rp30"})["structuredContent"]
    assert info["os"] == "mock-os-2.07" and info["calibration_source"] == "user"
    r = call(h, "rp_gen_set", {"board": "rp30", "channel": "1", "freq": 1000, "amplitude_vpp": 0.5}, 2)
    doc = json.loads((tmp_path / r["structuredContent"]["run"]["id"] / "result.json").read_text())
    assert doc["board"]["os"] == "mock-os-2.07" and doc["board"]["calibration_source"] == "user"


def test_board_read_sources(mock_harness):
    h = mock_harness()
    expect = {"monitor_ams": ("monitor", ["--ams"]), "monitor_clock": ("monitor", ["--clock"]),
              "monitor_versions": ("monitor", ["--versions"]), "monitor_fpga": ("monitor", ["--fpga"]),
              "calib_read": ("calib", ["--read"]), "daisy": ("daisy_tool", []), "led": ("led_control", ["--get"])}
    for i, (src, (tool, argv)) in enumerate(expect.items()):
        r = call(h, "rp_board_read", {"board": "rp30", "source": src}, i + 1)
        assert not r["isError"], (src, r)
        assert h.transport.calls[-1][1:3] == (tool, argv), src
    r = call(h, "rp_board_read", {"board": "rp30", "source": "monitor_read", "address": 0x40000000, "count": 4}, 20)
    assert not r["isError"] and h.transport.calls[-1][2] == ["--read", "0x40000000", "4"]
    r = call(h, "rp_board_read", {"board": "rp30", "source": "monitor_read", "address": 0x40000002}, 21)
    assert r["isError"] and "aligned" in r["structuredContent"]["error"]["message"]
    r = call(h, "rp_board_read", {"board": "rp30", "source": "monitor_read"}, 22)
    assert r["isError"]
    r = call(h, "rp_board_read", {"board": "rp30", "source": "calib_read", "factory": True}, 23)
    assert r["structuredContent"]["result"]["source"] == "factory"
    r = call(h, "rp_board_read", {"board": "rp30", "source": "monitor_write"}, 24)
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_PARAM"


def test_stream_client_and_status(mock_harness):
    h = mock_harness()
    r = call(h, "rp_stream_client", {"board": "rp30"})
    assert not r["isError"] and len(r["structuredContent"]["packages"]) == 2
    assert "rpsa_client --describe" in r["structuredContent"]["note"]
    h.transport.streaming_state = json.dumps({"state": "idle"})
    r = call(h, "rp_stream_status", {"board": "rp30"}, 2)
    sc = r["structuredContent"]
    assert not r["isError"] and sc["state"] == {"state": "idle"} and sc["service"]["active"] == "inactive"
    assert h.transport.http_calls == list(HTTP_PATHS)
    # no call touches the streaming server port or starts the service
    assert all("18901" not in " ".join(c[2]) for c in h.transport.calls)


def test_stream_client_login_and_old_board(mock_harness):
    h = mock_harness()
    h.transport.http[HTTP_PATHS[0]] = (401, "login")
    r = call(h, "rp_stream_client", {"board": "rp30"})
    assert r["isError"] and "web login" in r["structuredContent"]["error"]["message"]
    h.transport.http[HTTP_PATHS[0]] = (200, "rpsa_client-linux.tar.gz\n")
    r = call(h, "rp_stream_client", {"board": "rp30"}, 2)
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_UNSUPPORTED"


def test_help_knows_new_tools(mock_harness):
    h = mock_harness()
    r = call(h, "rp_help", {"tool": "rp_la_capture"})
    assert not r["isError"]
    assert "load_fpga" not in r["structuredContent"]["input_schema"]["properties"]
    assert [a["name"] for a in r["structuredContent"]["actions"]] == ["capture", "status"]
