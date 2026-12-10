"""rp-agent-mcp --mock <model> as a subprocess over stdio."""

from __future__ import annotations

import json
import os
import subprocess
import sys
import time
from pathlib import Path

import pytest

from conftest import GOLDEN_DIR, ROOT


class Proc:
    def __init__(self, tmp_path: Path, *extra: str):
        env = dict(os.environ, PYTHONPATH=str(ROOT / "src"), HOME=str(tmp_path),
                   XDG_CACHE_HOME=str(tmp_path / "cache"), XDG_STATE_HOME=str(tmp_path / "state"),
                   RP_AGENT_GOLDEN_DIR=str(GOLDEN_DIR))
        self.p = subprocess.Popen([sys.executable, "-m", "rp_agent", *extra], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env, bufsize=1)
        self.notifications: list = []

    def send(self, msg) -> None:
        self.p.stdin.write(json.dumps(msg) + "\n")
        self.p.stdin.flush()

    def recv(self) -> dict:
        line = self.p.stdout.readline()
        assert line, self.p.stderr.read()
        return json.loads(line)

    def request(self, req_id, method, params=None) -> dict:
        self.send({"jsonrpc": "2.0", "id": req_id, "method": method, "params": params or {}})
        while True:
            msg = self.recv()
            if "id" in msg:
                assert msg["id"] == req_id, msg
                return msg
            self.notifications.append(msg)

    def call(self, req_id, name, arguments) -> dict:
        return self.request(req_id, "tools/call", {"name": name, "arguments": arguments})["result"]

    def close(self) -> tuple[int, str]:
        self.p.stdin.close()
        code = self.p.wait(15)
        return code, self.p.stderr.read()


def init(proc: Proc) -> dict:
    r = proc.request(0, "initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                       "clientInfo": {"name": "pytest", "version": "1"}})
    proc.send({"jsonrpc": "2.0", "method": "notifications/initialized"})
    return r


BOARD_TOOLS = {"rp_gen_set", "rp_gen_stop", "rp_gen_status", "rp_acq_capture", "rp_measure_response"}


@pytest.mark.parametrize("model", ["STEM_125_14_v1_1", "STEM_125_14_Z7020_4IN_v1_0", "STEM_250_12_v1_1"])
def test_session(tmp_path, model):
    runs = tmp_path / "runs"
    proc = Proc(tmp_path, "--mock", model, "--runs-dir", str(runs))
    try:
        r = init(proc)
        assert r["result"]["serverInfo"]["name"] == "rp-agent-mcp"
        tools = {t["name"]: t for t in proc.request(1, "tools/list")["result"]["tools"]}
        assert BOARD_TOOLS <= set(tools) and {"rp_board_info", "rp_help", "rp_status", "rp_lock"} <= set(tools)
        assert "baseline" in tools["rp_gen_set"]["description"]

        info = proc.call(2, "rp_board_info", {"board": "rp30"})
        assert info["isError"] is False and info["structuredContent"]["model"]["enum"] == model
        assert info["structuredContent"]["ecosystem"] == "mock-0.0"
        assert {"jsonrpc": "2.0", "method": "notifications/tools/list_changed"} in proc.notifications
        tools2 = {t["name"]: t for t in proc.request(3, "tools/list")["result"]["tools"]}
        assert BOARD_TOOLS <= set(tools2)
        assert "baseline" not in tools2["rp_gen_set"]["description"]
        assert tools2["rp_gen_set"]["description"] != tools["rp_gen_set"]["description"]
        if model == "STEM_250_12_v1_1":
            assert (tools2["rp_gen_set"]["inputSchema"]["properties"]["freq"]["maximum"]
                    != tools["rp_gen_set"]["inputSchema"]["properties"]["freq"]["maximum"])

        lock = proc.call(4, "rp_lock", {"board": "rp30", "purpose": "e2e"})
        assert lock["isError"] is False and lock["structuredContent"]["result"]["token"] == "(kept by the server)"

        gen = proc.call(5, "rp_gen_set", {"board": "rp30", "channel": "1", "freq": 1000, "amplitude_vpp": 1.0})
        if model == "STEM_125_14_Z7020_4IN_v1_0":
            assert gen["isError"] and gen["structuredContent"]["error"]["name"] == "E_UNSUPPORTED"
        else:
            assert gen["isError"] is False, gen
            cap = proc.call(6, "rp_acq_capture", {"board": "rp30", "samples": 16384, "decimation": 64,
                                                   "channel": ["1"]})
            assert cap["isError"] is False, cap
            sc = cap["structuredContent"]
            ch = sc["result"]["channels"][0]
            assert ch["frequency_hz"] == pytest.approx(1000, rel=0.01)
            assert ch["peak_to_peak_v"] == pytest.approx(1.0, rel=0.05)
            f = sc["run"]["files"][0]
            assert f["verified"] and Path(f["path"]).is_file()
            assert (runs / sc["run"]["id"] / "result.json").is_file()
            lst = proc.call(7, "rp_runs", {"board": "rp30"})["structuredContent"]["runs"]
            assert {x["mcp_tool"] for x in lst} == {"rp_gen_set", "rp_acq_capture"}
            assert proc.call(8, "rp_gen_stop", {"board": "rp30"})["isError"] is False

        st = proc.call(9, "rp_status", {"board": "rp30"})
        assert st["structuredContent"]["own_lease"]["held"] is True
        assert proc.call(10, "rp_release", {"board": "rp30"})["isError"] is False
        assert proc.request(11, "ping")["result"] == {}
    finally:
        code, err = proc.close()
    assert code == 0, err
    assert "end of input" in err
    assert (tmp_path / "state" / "rp-agent" / "log").is_file()
    assert not (tmp_path / "cache" / "rp-agent" / "describe").exists()


def test_lease_released_at_eof(tmp_path):
    proc = Proc(tmp_path, "--mock", "STEM_125_14_v1_1", "--log-file", "", "--lease-dir", str(tmp_path / "lease"))
    try:
        init(proc)
        assert proc.call(1, "rp_lock", {"board": "rp30"})["isError"] is False
        f = tmp_path / "lease" / "rp30"
        assert f.is_file() and (f.stat().st_mode & 0o777) == 0o600
    finally:
        code, err = proc.close()
    assert code == 0 and "released the lease of rp30" in err
    assert not (tmp_path / "lease" / "rp30").exists()


def test_cancel_over_stdio(tmp_path):
    proc = Proc(tmp_path, "--mock", "STEM_125_14_v1_1", "--mock-scenario", "profiles=slow", "--log-file", "")
    try:
        init(proc)
        proc.send({"jsonrpc": "2.0", "id": 5, "method": "tools/call",
                   "params": {"name": "rp_board_info", "arguments": {"board": "rp30"}}})
        time.sleep(0.3)
        proc.send({"jsonrpc": "2.0", "method": "notifications/cancelled", "params": {"requestId": 5, "reason": "t"}})
        # no answer to 5: the next answer is the ping
        assert proc.request(6, "ping")["id"] == 6
    finally:
        code, err = proc.close()
    assert code == 0 and "cancel request 5" in err


def test_bad_mock_model(tmp_path):
    proc = Proc(tmp_path, "--mock", "STEM_NOPE", "--log-file", "")
    code, err = proc.close()
    assert code != 0 and "unknown model" in err


def test_garbage_line_does_not_stop_the_server(tmp_path):
    proc = Proc(tmp_path, "--mock", "STEM_125_14_v1_1", "--log-file", "")
    try:
        proc.p.stdin.write("this is not json\n")
        proc.p.stdin.flush()
        assert proc.recv()["error"]["code"] == -32700
        assert proc.request(1, "ping")["result"] == {}
    finally:
        code, _ = proc.close()
    assert code == 0


def test_capture_measure_compare_over_stdio(tmp_path):
    runs = tmp_path / "runs"
    proc = Proc(tmp_path, "--mock", "STEM_125_14_v1_1", "--runs-dir", str(runs), "--allow-fpga-load")
    try:
        init(proc)
        tools = {t["name"]: t for t in proc.request(1, "tools/list")["result"]["tools"]}
        assert "load_fpga" in tools["rp_la_capture"]["inputSchema"]["properties"]
        assert not proc.call(2, "rp_gen_set", {"board": "rp30", "channel": 1, "freq": 2000, "amplitude_vpp": 1.0})["isError"]
        cap = proc.call(3, "rp_acq_capture", {"board": "rp30", "channel": [1], "decimation": 64})
        rid = cap["structuredContent"]["run"]["id"]
        m = proc.call(4, "rp_measure", {"run_id": rid})
        assert m["structuredContent"]["channels"][0]["frequency_hz"] == pytest.approx(2000, rel=0.01)
        v = proc.call(5, "rp_compare", {"run_id": rid, "reference": [
            {"metric": "peak_to_peak_v", "channel": "1", "value": 1.0, "tol_rel": 0.05}]})
        assert v["structuredContent"]["verdict"] == "pass"
        doc = json.loads((runs / rid / "result.json").read_text())
        assert doc["verdict"]["verdict"] == "pass" and doc["board"]["os"] == "mock-os-2.07"
    finally:
        code, err = proc.close()
    assert code == 0, err
