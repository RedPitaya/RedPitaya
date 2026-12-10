"""Leases (token file 0600, renew, release) and the run store."""

from __future__ import annotations

import json
import os
import time

from rp_agent.core.runs import RunStore
from rp_agent.drivers.lease import LeaseManager
from rp_agent.mock.transport import MockTransport


def test_take_renew_release(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    lm = LeaseManager(t, tmp_path / "lease", owner="me@host")
    o = lm.take("rp30", 600, "test")
    assert not o.is_error and o.structured["result"]["token"] == "(kept by the server)"
    f = tmp_path / "lease" / "rp30"
    assert f.is_file() and (f.stat().st_mode & 0o777) == 0o600
    assert (tmp_path / "lease").stat().st_mode & 0o777 == 0o700
    token = json.loads(f.read_text())["token"]
    assert t.lease["token"] == token and lm.env("rp30") == {"RP_LEASE_TOKEN": token}

    o2 = lm.take("rp30", 900, "test")  # own lease: renew
    assert not o2.is_error and o2.structured["server"]["renewed"] is True
    assert t.lease["token"] == token

    # a new server process finds the token file
    lm2 = LeaseManager(t, tmp_path / "lease")
    assert lm2.holds("rp30")
    assert not lm2.release("rp30").is_error
    assert t.lease is None and not f.exists()


def test_other_owner_is_busy(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1", {"lease": "leased"})
    lm = LeaseManager(t, None)
    o = lm.take("rp30", 60, "x")
    assert o.is_error and o.structured["error"]["name"] == "E_BUSY"
    assert o.structured["server"]["retryable"] is True
    assert not lm.holds("rp30")


def test_maybe_renew(golden):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    lm = LeaseManager(t, None)
    lm.take("rp30", 100, "x")
    lease = lm.get("rp30")
    before = len(t.calls)
    lm.maybe_renew("rp30")
    assert len(t.calls) == before  # 100 % left
    lease.until = time.time() + 10  # 10 % left
    lm.maybe_renew("rp30")
    assert t.calls[-1][2][0] == "--renew" and lease.until > time.time() + 90


def test_expired_token_is_dropped(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    lm = LeaseManager(t, tmp_path)
    lm.take("rp30", 100, "x")
    lm.get("rp30").until = time.time() - 1
    assert lm.env("rp30") == {} and not (tmp_path / "rp30").exists()


def test_renew_of_a_lost_lease_takes_a_new_one(golden):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    lm = LeaseManager(t, None)
    lm.take("rp30", 100, "x")
    t.lease = None  # broken on the board
    o = lm.take("rp30", 100, "x")
    assert not o.is_error and t.lease is not None and lm.env("rp30")["RP_LEASE_TOKEN"] == t.lease["token"]


def test_release_all(golden, tmp_path):
    t = MockTransport(golden, "STEM_125_14_v1_1")
    lm = LeaseManager(t, tmp_path)
    lm.take("rp30", 100, "x")
    lm.release_all()
    assert t.lease is None and lm.aliases() == []


def test_runs(tmp_path):
    rs = RunStore(tmp_path, max_runs=3)
    ids = []
    for i in range(5):
        run = rs.create("root@10.0.0.1", "rp_acq_capture" if i % 2 else "rp_gen_set")
        (run.dir / "x.bin").write_bytes(b"1234")
        rs.write_result(run, {"board": {"alias": "rp30" if i < 4 else "rp31"}, "tool": "t",
                              "mcp_tool": "rp_acq_capture" if i % 2 else "rp_gen_set",
                              "envelope": {"ok": True}, "files": [{}], "verdict": {"verdict": "inconclusive"}})
        assert not (run.dir / "result.json.new").exists()
        ids.append(run.id)
        time.sleep(0.01)
    assert "root_10.0.0.1" in ids[0] and "@" not in ids[0]
    listed = rs.list(10)
    assert len(listed) == 3  # max_runs
    assert rs.list(10, board="rp31")[0]["id"] == ids[4]
    assert all(x["mcp_tool"] == "rp_acq_capture" for x in rs.list(10, tool="rp_acq_capture"))
    assert rs.get("../../etc") is None


def test_runs_max_bytes(tmp_path):
    rs = RunStore(tmp_path, max_runs=100, max_bytes=3000)
    for _ in range(3):
        run = rs.create("rp30", "t")
        (run.dir / "d").write_bytes(os.urandom(1500))
        rs.write_result(run, {"board": {"alias": "rp30"}})
    assert len(rs.list(10)) <= 2
