"""32.7: BIN v1/CSV reader, stats.h measurements, rp_measure and rp_compare."""

from __future__ import annotations

import json
import math
import struct

import pytest

from rp_agent.core import binfile, measure
from rp_agent.mock import signals

_FILE = struct.Struct("<8sHHBBHQIIq24s")
_CHANNEL = struct.Struct("<BBHBBHff16s")
_BLOCK = struct.Struct("<IBBHIIQQQQ")


def make_bin(chans, clock=125_000_000, dec=1, blocks=1):
    """chans: list of (id, stype, flags, vpc, off, values)."""
    hs = 64 + 32 * len(chans)
    out = bytearray(_FILE.pack(b"RPSTREAM", 1, hs, 1, len(chans), 0, clock, dec, 0, 0, bytes(24)))
    for cid, st, fl, vpc, off, _ in chans:
        out += _CHANNEL.pack(cid, st, fl, 14, 1, 0, vpc, off, bytes(16))
    code = {1: "b", 2: "h", 3: "f"}
    for idx, (_, st, _, _, _, vals) in enumerate(chans):
        step = math.ceil(len(vals) / blocks)
        for b in range(blocks):
            part = vals[b * step:(b + 1) * step]
            data = struct.pack(f"<{len(part)}{code[st]}", *part)
            out += _BLOCK.pack(0x4B425052, idx, 0, 0, len(data), 0, len(part), 3 if b else 0, 0, 0)
            out += data + bytes((8 - len(data) % 8) % 8)
    return bytes(out)


def test_bin_types_and_scale():
    data = make_bin([(1, 1, 2, 0.5, 0.1, [1, -2, 3]), (2, 2, 0, 0.0, 0.0, [100, -100, 7]),
                     (3, 3, 0, 0.0, 0.0, [0.25, -0.5, 1.0])], dec=4, blocks=2)
    f = binfile.read_bin(data)
    assert f.rate_hz == 125_000_000 / 4 and f.source == "adc" and f.lost_samples == 3 * 3
    c1, c2, c3 = f.channels
    assert c1.unit == "V" and c1.values == pytest.approx([0.6, -0.9, 1.6])
    assert c2.unit == "counts" and c2.values == [100, -100, 7]
    assert c3.unit == "V" and c3.values == [0.25, -0.5, 1.0]
    assert f.channel("2") is c2 and f.channel("ch3") is c3


def test_bin_errors():
    good = make_bin([(1, 2, 2, 1.0, 0.0, [1, 2, 3])])
    with pytest.raises(binfile.FileFormatError):
        binfile.read_bin(b"NOTMAGIC" + good[8:])
    with pytest.raises(binfile.FileFormatError):
        binfile.read_bin(good[:-10])
    with pytest.raises(binfile.FileFormatError):
        binfile.read_bin(make_bin([(1, 2, 2, 1.0, 0.0, [])])[:64] + _CHANNEL.pack(1, 4, 0, 0, 0, 0, 0, 0, bytes(16)))


def test_bin_of_the_mock_tool():
    volts = signals.samples(signals.Wave("sine", 1000, 0.4), 5000, 1e6, 1.0)
    blob = signals.write_bin({1: volts}, 1e6, 125_000_000, 125, 14, 1.0)
    f = binfile.read_bin(blob)
    assert f.rate_hz == 1e6
    assert f.channels[0].values == pytest.approx(volts, abs=1.0 / 8192)


def test_csv():
    f = binfile.read_csv("time_s,ch1_v,ch2_v\n0,1,2\n0.001,3,4\n0.002,5,6\n")
    assert f.rate_hz == pytest.approx(1000) and [c.id for c in f.channels] == [1, 2]
    assert f.channel(2).values == [2, 4, 6] and f.channel(1).unit == "V"
    with pytest.raises(binfile.FileFormatError):
        binfile.read_csv("time_s,ch1_v\n0,1,2\n")


def test_summary_of_a_sine():
    rate, n = 1e6, 20000
    x = [0.5 * math.sin(2 * math.pi * 1250.0 * i / rate) + 0.1 for i in range(n)]
    s = measure.summarize(x, rate)
    assert s["frequency_hz"] == pytest.approx(1250.0, rel=1e-5)
    assert s["peak_to_peak_v"] == pytest.approx(1.0, rel=1e-4)
    assert s["mean_v"] == pytest.approx(0.1, abs=2e-3)
    assert s["ac_rms_v"] == pytest.approx(0.5 / math.sqrt(2), rel=2e-3)
    assert s["rms_v"] == pytest.approx(math.sqrt(0.01 + 0.125), rel=2e-3)
    assert s["duty_pct"] == pytest.approx(50, abs=0.1)
    assert s["period_jitter_s"] < 1e-8
    assert len(s["preview"]["min_v"]) == 200 and s["preview"]["bin_s"] == pytest.approx(n / 200 / rate)


def test_square_duty_and_edges():
    rate = 1e6
    x = [1.0 if (i % 1000) < 300 else 0.0 for i in range(10050)]
    s = measure.summarize(x, rate)
    assert s["duty_pct"] == pytest.approx(30, abs=0.2)
    assert s["frequency_hz"] == pytest.approx(1000, rel=1e-6)
    assert s["rising_edges"] == 10 and s["falling_edges"] == 10


def test_flat_signal_has_no_frequency():
    s = measure.summarize([0.2] * 100, 1e6)
    assert s["frequency_hz"] is None and s["rising_edges"] == 0 and s["peak_to_peak_v"] == 0


def test_delay_between_channels():
    rate, f = 1e6, 1000.0
    a = [math.sin(2 * math.pi * f * i / rate) for i in range(20000)]
    b = [math.sin(2 * math.pi * f * (i / rate - 50e-6)) for i in range(20000)]
    sa, sb = measure.summarize(a, rate), measure.summarize(b, rate)
    assert measure.delay_s(sa["_rises"], sb["_rises"], rate) == pytest.approx(50e-6, abs=1e-7)
    assert measure.delay_s(sb["_rises"], sa["_rises"], rate) == pytest.approx(-50e-6, abs=1e-7)


def test_agrees_with_the_tool_summary(mock_harness, tmp_path):
    """The host measurement of the file and the summary the (mock) tool gave for the same samples."""
    h = mock_harness(runs_root=tmp_path)
    h.call("rp_gen_set", {"board": "rp30", "channel": "1", "freq": 20000, "amplitude_vpp": 0.6, "wave": "square"}, 1)
    cap = h.call("rp_acq_capture", {"board": "rp30", "channel": [1], "samples": 16384, "decimation": 8}, 2)["result"]
    tool = cap["structuredContent"]["result"]["channels"][0]
    rid = cap["structuredContent"]["run"]["id"]
    r = h.call("rp_measure", {"run_id": rid}, 3)["result"]
    assert not r["isError"], r
    ours = r["structuredContent"]["channels"][0]
    for key in ("frequency_hz", "peak_to_peak_v", "rms_v", "mean_v", "min_v", "max_v"):
        assert ours[key] == pytest.approx(tool[key], rel=2e-3, abs=2e-4), key
    assert ours["duty_pct"] == pytest.approx(50, abs=1)
    doc = json.loads((tmp_path / rid / "result.json").read_text())
    assert doc["measure"]["channels"][0]["frequency_hz"] == ours["frequency_hz"]


def test_measure_filters_and_errors(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    cap = h.call("rp_acq_capture", {"board": "rp30", "samples": 2000}, 1)["result"]
    rid = cap["structuredContent"]["run"]["id"]
    r = h.call("rp_measure", {"run_id": rid, "channel": 2, "metrics": ["rms_v"]}, 2)["result"]
    row = r["structuredContent"]["channels"]
    assert [x["channel"] for x in row] == [2] and set(row[0]) == {"channel", "unit", "rms_v"}
    r = h.call("rp_measure", {"run_id": rid, "channel": "9"}, 3)["result"]
    assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_PARAM"
    r = h.call("rp_measure", {"run_id": "20260101-000000-x-y-abcd"}, 4)["result"]
    assert r["isError"]
    gen = h.call("rp_gen_set", {"board": "rp30", "channel": "1", "freq": 1000, "amplitude_vpp": 0.5}, 5)["result"]
    r = h.call("rp_measure", {"run_id": gen["structuredContent"]["run"]["id"]}, 6)["result"]
    assert r["isError"] and "no BIN/CSV" in r["structuredContent"]["error"]["message"]


def test_compare_verdicts(mock_harness, tmp_path):
    h = mock_harness(runs_root=tmp_path)
    h.call("rp_gen_set", {"board": "rp30", "channel": "1", "freq": 10000, "amplitude_vpp": 0.8}, 1)
    cap = h.call("rp_acq_capture", {"board": "rp30", "channel": ["1"], "decimation": 8}, 2)["result"]
    rid = cap["structuredContent"]["run"]["id"]
    ok = h.call("rp_compare", {"run_id": rid, "reference": [
        {"metric": "frequency_hz", "channel": 1, "value": 10000, "tol_rel": 0.01},
        {"metric": "peak_to_peak_v", "value": 0.8, "tol_abs": 0.02},
        {"field": "channels[0].frequency_hz", "value": 10000, "tol_rel": 0.01}]}, 3)["result"]
    assert not ok["isError"], ok
    assert ok["structuredContent"]["verdict"] == "pass" and len(ok["structuredContent"]["checks"]) == 3
    doc = json.loads((tmp_path / rid / "result.json").read_text())
    assert doc["verdict"]["verdict"] == "pass" and "measure" in doc

    bad = h.call("rp_compare", {"run_id": rid, "reference": [
        {"metric": "frequency_hz", "value": 12000, "tol_rel": 0.01}]}, 4)["result"]
    assert not bad["isError"] and bad["structuredContent"]["verdict"] == "fail"
    assert "off by" in bad["structuredContent"]["reasons"][0]

    inc = h.call("rp_compare", {"run_id": rid, "reference": [
        {"field": "channels[5].rms_v", "value": 1, "tol_abs": 0.1}]}, 5)["result"]
    assert inc["structuredContent"]["verdict"] == "inconclusive"
    assert json.loads((tmp_path / rid / "result.json").read_text())["verdict"]["verdict"] == "inconclusive"

    for i, ref in enumerate(({"value": 1, "tol_abs": 1}, {"metric": "rms_v", "field": "x", "value": 1, "tol_abs": 1},
                             {"metric": "rms_v", "value": 1})):
        r = h.call("rp_compare", {"run_id": rid, "reference": [ref]}, 10 + i)["result"]
        assert r["isError"] and r["structuredContent"]["error"]["name"] == "E_PARAM", ref


def test_lookup_and_check():
    doc = {"inputs": [{"gain": 0.5}, {"gain": 1.0}]}
    assert measure.lookup(doc, "inputs[1].gain") == 1.0
    assert measure.lookup(doc, "inputs[-1].gain") == 1.0
    with pytest.raises(KeyError):
        measure.lookup(doc, "inputs[2].gain")
    assert measure.check("x", 1.004, 1.0, None, 0.005)["result"] == "pass"
    assert measure.check("x", 1.006, 1.0, None, 0.005)["result"] == "fail"
    assert measure.check("x", None, 1.0, 0.1, None)["result"] == "inconclusive"
    assert measure.verdict([])["verdict"] == "inconclusive"
