"""MockTransport: a board made of golden files (design 3.11). Not an ssh server: it replaces the Transport.

- `--describe`: the golden file of the model; numbers are checked against its ranges (E_RANGE);
- `profiles` (print, status): built from board_models.json and the mock state;
- `lease`: show/take/renew/release with tokens, like the real tool (another owner's lease: E_BUSY);
- `rp-generate`: set/start/stop/status keep what was set; `rp-acquire` and `rp-measure` see the
  outputs looped back (OUTn -> INn), write BIN v1 or CSV files into a fake file system (fetch reads
  them) and give the summary of the samples;
- any other call: a result made from the declared result_fields of the action;
- tools that need the fast DAC end with E_UNSUPPORTED on a model without one (4-input boards);
- scenarios per tool: busy, timeout, hw, no_envelope, ssh255, missing, slow (waits for a cancel or
  the host timeout, then 130), corrupt (fetch gives other bytes than were written); `lease=leased`
  starts with a lease of another owner.
"""

from __future__ import annotations

import copy
import hashlib
import json
import math
import posixpath
import secrets
import threading
import time
from pathlib import Path
from typing import Any

from rp_agent.core.cancel import CancelToken
from rp_agent.core.golden import Golden
from rp_agent.core.safety import BOARD_TOOLS, check_board, check_tool
from rp_agent.drivers.transport import (HTTP_PATHS, STREAMING_STATE, VERSION_FILE, DescribeAll, RunResult,
                                        Transport, remote_run_dir)
from rp_agent.mock import signals

SCENARIOS = ("busy", "timeout", "hw", "no_envelope", "ssh255", "missing", "slow", "corrupt", "leased")
NEEDS_DAC = ("rp-generate", "rp-measure", "bode", "lcr")
CONFIGURES_FPGA = ("rp-generate", "rp-acquire", "rp-measure", "rp-la", "bode", "lcr", "rp-spectrum")
MOCK_ECOSYSTEM = "mock-0.0"
MOCK_OS = "mock-os-2.07"
MOCK_CALIBRATION = "user"
FILE_TOOLS = ("rp-la", "bode", "rp-spectrum")
MOCK_CLIENTS = [
    {"file": "rpsa_client-linux-x86_64-2.0.tar.gz", "url": "/streaming/rpsa_client-linux-x86_64-2.0.tar.gz",
     "kind": "console", "platform": "linux-x86_64", "version": "2.0", "size_bytes": 1048576},
    {"file": "rpsa_client-windows-x86_64-2.0.zip", "url": "/streaming/rpsa_client-windows-x86_64-2.0.zip",
     "kind": "console", "platform": "windows-x86_64", "version": "2.0", "size_bytes": 1153433},
]

_SAMPLE = {"string": "", "float": 0.0, "uint": 0, "int": 0, "bool": False, "any": None}
_SI = {"G": 1e9, "M": 1e6, "k": 1e3, "m": 1e-3, "u": 1e-6, "n": 1e-9}


class ToolFail(Exception):
    def __init__(self, code: int, name: str, message: str, remedy: str, details: dict | None = None):
        super().__init__(message)
        self.env = _error_env("", code, name, message, remedy, details or {})
        self.code = code


class MockTransport(Transport):
    def __init__(self, golden: Golden, model_enum: str, scenarios: dict[str, str] | None = None,
                 ecosystem: str = MOCK_ECOSYSTEM, slow_s: float = 3600.0):
        if golden.model(model_enum) is None:
            raise ValueError(f"unknown model {model_enum!r}; known: {', '.join(m['model_enum'] for m in golden.models())}")
        for tool, sc in (scenarios or {}).items():
            if sc not in SCENARIOS:
                raise ValueError(f"unknown scenario {sc!r} for {tool}; known: {', '.join(SCENARIOS)}")
        self.golden = golden
        self.model_enum = model_enum
        self.facts = golden.model(model_enum)
        self.scenarios = dict(scenarios or {})
        self.ecosystem = ecosystem
        self.slow_s = slow_s
        self.calls: list[tuple[str, str, list[str], dict]] = []
        self.describe_calls = 0
        self.files: dict[str, bytes] = {}
        self.dirs: set[str] = set()
        self.gen: dict[int, dict] = {}
        self.lease: dict | None = None
        if self.scenarios.get("lease") == "leased":
            now = int(time.time())
            self.lease = {"token": "other-token", "owner": "someone@elsewhere", "client": "other",
                          "purpose": "another test", "since": now, "until": now + 3600}
        self.streaming_state: str | None = None
        self.http: dict[str, tuple[int | None, str]] = {
            HTTP_PATHS[0]: (200, json.dumps(MOCK_CLIENTS)),
            HTTP_PATHS[1]: (200, json.dumps({"present": True, "active": "inactive", "enabled": "disabled",
                                             "scpi": "inactive", "check": None, "error": ""})),
        }
        self.http_calls: list[str] = []
        self._lock = threading.RLock()

    # --- Transport ---------------------------------------------------------------------------

    def run(self, board: str, tool: str, args: list[str], *, env: dict[str, str] | None = None,
            timeout_s: float = 30.0, cancel: CancelToken | None = None, run_id: str | None = None) -> RunResult:
        check_board(board)
        check_tool(tool)
        env = dict(env or {})
        with self._lock:
            self.calls.append((board, tool, list(args), env))
            if run_id is not None:
                self.dirs.add(remote_run_dir(run_id))
        started = time.monotonic()
        scenario = self.scenarios.get(tool)
        if scenario == "ssh255":
            return RunResult(255, "", f"ssh: Could not resolve hostname {board}: Name or service not known\n")
        if scenario == "missing":
            return RunResult(127, "", f"env: '{tool}': No such file or directory\n")
        if scenario == "no_envelope":
            return RunResult(139, "partial outp", "Segmentation fault\n")

        d = self.golden.describe(tool, self.model_enum)
        if d is None:
            return RunResult(127, "", f"env: '{tool}': No such file or directory\n")

        if scenario == "slow":
            token = cancel or CancelToken()
            fired = token.wait(min(self.slow_s, timeout_s))
            timed_out = not fired and timeout_s <= self.slow_s
            env_ = _error_env(tool, 130, "E_INTERRUPTED", "Interrupted by SIGTERM", "Run it again.",
                              {"signal": 15, "cleanup": "done"})
            return RunResult(130, _line(env_, time.monotonic() - started), "", time.monotonic() - started,
                             cancelled=fired, timed_out=timed_out)
        if scenario == "busy":
            env_ = _error_env(tool, 4, "E_BUSY", "The fast DAC is used by rp-generate (pid 812)",
                              "Wait until it ends or stop it: kill 812",
                              {"holder": "tool", "subsystem": "fast_dac", "pid": 812, "tool": "rp-generate"})
            return RunResult(4, _line(env_), "")
        if scenario == "timeout":
            env_ = _error_env(tool, 5, "E_TIMEOUT", "The trigger did not come within 1 s",
                              "Check the signal and the trigger level.", {"timeout_s": 1})
            return RunResult(5, _line(env_), "")
        if scenario == "hw":
            env_ = _error_env(tool, 6, "E_HW", "rp_Init failed", "Check the FPGA image.", {"call": "rp_Init"})
            return RunResult(6, _line(env_), "")

        try:
            action, values = parse_args(d, args)
            with self._lock:
                result, warnings = self._handle(tool, d, action, values, env)
        except ToolFail as fail:
            fail.env["tool"] = tool
            return RunResult(fail.code, _line(fail.env), "")
        env_ = {"schema": "rp-cli/1", "tool": tool, "ok": True, "result": result, "warnings": warnings}
        return RunResult(0, _line(env_, time.monotonic() - started), "", time.monotonic() - started)

    def describe_all(self, board: str, tools: list[str], timeout_s: float = 30.0) -> DescribeAll:
        check_board(board)
        with self._lock:
            self.describe_calls += 1
        out = DescribeAll()
        for t in tools:
            check_tool(t)
            line = None if self.scenarios.get(t) == "missing" else self.golden.describe_line(t, self.model_enum)
            if line is None:
                out.missing[t] = "not on the board (older ecosystem)"
            else:
                out.lines[t] = line
        return out

    def read_text(self, board: str, path: str, timeout_s: float = 10.0) -> str | None:
        check_board(board)
        if path == VERSION_FILE:
            return ("#" * 78 + "\n# Red Pitaya GNU/Linux Ecosystem\n"
                    f"# Version: {self.ecosystem}\n# Branch: mock\n" + "#" * 78 + "\n")
        if path == STREAMING_STATE:
            return self.streaming_state
        return None

    def fetch(self, board: str, remote_path: str, local_path: Path, timeout_s: float = 120.0) -> str | None:
        check_board(board)
        with self._lock:
            data = self.files.get(remote_path)
        if data is None:
            return f"cat {remote_path} failed (1): No such file or directory"
        if any(self.scenarios.get(t) == "corrupt" for t in self.scenarios):
            data = data[:-1] + bytes([data[-1] ^ 0xFF])
        Path(local_path).write_bytes(data)
        return None

    def http_get(self, board: str, path: str, timeout_s: float = 10.0) -> tuple[int | None, str]:
        check_board(board)
        if path not in HTTP_PATHS:
            raise ValueError(f"path {path!r} is not one of the read-only pages")
        with self._lock:
            self.http_calls.append(path)
            return self.http.get(path, (404, "not found"))

    def remove_run_dir(self, board: str, run_id: str) -> None:
        base = remote_run_dir(run_id)
        with self._lock:
            for p in [p for p in self.files if p.startswith(base + "/")]:
                del self.files[p]
            self.dirs.discard(base)

    # --- the tools ---------------------------------------------------------------------------

    def _handle(self, tool: str, d: dict, action: str | None, v: dict, env: dict) -> tuple[dict, list]:
        if tool in NEEDS_DAC and not self.facts["dac_present"]:
            raise ToolFail(7, "E_UNSUPPORTED", f"{self.facts['model_name']} has no fast DAC",
                           "Use a board model with outputs.", {"model": self.model_enum})
        kind = next((a["kind"] for a in d["actions"] if a["name"] == action), "configure")
        if tool in CONFIGURES_FPGA and kind != "read":
            self._check_lease(env)
        result = synth_result(d, action)
        if tool == "profiles":
            if action == "status":
                self._fill_status(result, env)
            elif action in (None, "print"):
                _fill_profiles(result, self.facts)
        elif tool == "lease":
            result = self._lease(action, v, env)
        elif tool == "rp-generate":
            self._generate(result, action, v)
        elif tool == "rp-acquire" and action in ("capture", None):
            self._acquire(result, v)
        elif tool == "rp-measure":
            self._measure(result, v)
        elif tool == "monitor" and action == "versions":
            result.update({"ecosystem": self.ecosystem, "os": MOCK_OS, "model_name": self.facts["model_name"],
                           "model_id": self.facts["model_id"], "fpga": "mock"})
        elif tool == "calib" and action in ("read", None):
            result.update({"source": "factory" if v.get("factory") else MOCK_CALIBRATION, "in_use": True})
        elif (tool in FILE_TOOLS or tool not in BOARD_TOOLS) and v.get("out"):
            self._write_blob(result, tool, v)
        elif tool == "rp-board-check":
            result.update({"free": True, "image": "v0.94", "needed": "v0.94", "holders": []})
        return result, []

    def _lease_active(self) -> bool:
        return self.lease is not None and self.lease["until"] > time.time()

    def _check_lease(self, env: dict) -> None:
        if self._lease_active() and env.get("RP_LEASE_TOKEN") != self.lease["token"]:  # type: ignore[index]
            ls = self.lease
            raise ToolFail(4, "E_BUSY", f"The board is leased by {ls['owner']} ({ls['purpose']})",  # type: ignore[index]
                           "Wait until the lease ends or ask its owner to release it.",
                           {"holder": "lease", "owner": ls["owner"], "until": ls["until"]})  # type: ignore[index]

    def _lease(self, action: str | None, v: dict, env: dict) -> dict:
        now = int(time.time())
        mine = self._lease_active() and env.get("RP_LEASE_TOKEN") == self.lease["token"]  # type: ignore[index]
        if action == "take":
            if self._lease_active() and not mine:
                self._check_lease(env)
            ttl = int(_seconds(v.get("ttl", "600")))
            self.lease = {"token": secrets.token_hex(16), "owner": v.get("owner", "user@host"),
                          "client": v.get("client", ""), "purpose": v.get("purpose", ""), "since": now,
                          "until": now + ttl}
            return dict(self._lease_view(now), token=self.lease["token"], taken_over=None)
        if action == "renew":
            if not mine:
                raise ToolFail(4, "E_BUSY", "No lease of yours to renew", "Take one: lease --take",
                               {"holder": "lease"})
            self.lease["until"] = now + int(_seconds(v.get("ttl", "600")))  # type: ignore[index]
            return {"until": self.lease["until"], "remaining_s": self.lease["until"] - now}  # type: ignore[index]
        if action == "release":
            if mine:
                self.lease = None
                return {"released": True}
            if self._lease_active():
                self._check_lease(env)
            return {"released": False}
        return self._lease_view(now)

    def _lease_view(self, now: int) -> dict:
        if not self._lease_active():
            return {"leased": False, "owner": None, "client": None, "purpose": None, "since": None, "until": None,
                    "active": False, "remaining_s": 0}
        ls = self.lease
        return {"leased": True, "owner": ls["owner"], "client": ls["client"], "purpose": ls["purpose"],  # type: ignore[index]
                "since": ls["since"], "until": ls["until"], "active": True, "remaining_s": ls["until"] - now}  # type: ignore[index]

    def _fill_status(self, result: dict, env: dict) -> None:
        now = int(time.time())
        view = self._lease_view(now)
        lease = result.get("lease")
        if isinstance(lease, dict):
            for k in ("owner", "client", "purpose", "since", "until", "active", "remaining_s"):
                if k in lease:
                    lease[k] = view[k]
            lease["yours"] = bool(view["active"] and env.get("RP_LEASE_TOKEN") == self.lease["token"])  # type: ignore[index]
        fpga = result.get("fpga")
        if isinstance(fpga, dict):
            fpga.update({"image": "v0.94", "base": "v0.94", "applied": True})
        result["free"] = not view["active"] or bool(lease and lease.get("yours"))
        result["holders"] = [] if result["free"] else [{"kind": "lease", "message": f"leased by {view['owner']}"}]
        result["locks"] = []

    def _generate(self, result: dict, action: str | None, v: dict) -> None:
        nch = self.facts["dac_channels"]
        chans = _channels(v.get("channel"), nch)
        if action in ("set", None):
            if "channel" not in v:
                chans = [1]
            for ch in chans:
                self.gen[ch] = {
                    "wave": signals.Wave(v.get("wave", "sine"), _num(v.get("freq", "1000")),
                                         _num(v.get("amplitude", "1")) / 2, _num(v.get("offset", "0")),
                                         _num(v.get("phase", "0"))),
                    "state": "ready" if v.get("no_start") else "on"}
        elif action == "start":
            for ch in chans:
                if ch in self.gen:
                    self.gen[ch]["state"] = "on"
        elif action == "stop":
            for ch in chans:
                if ch in self.gen:
                    self.gen[ch]["state"] = "off"
                    self.gen[ch]["wave"].amplitude_v = 0.0
                    self.gen[ch]["wave"].offset_v = 0.0
        shown = chans if action in ("set", None, "start", "stop") else list(range(1, nch + 1))
        if "channels" in result and result["channels"]:
            template = result["channels"][0]
            rows = []
            for ch in shown:
                row = copy.deepcopy(template)
                g = self.gen.get(ch)
                row.update({"channel": ch, "state": g["state"] if g else "unknown",
                            "enabled": bool(g and g["state"] == "on")})
                if g:
                    w = g["wave"]
                    for k, val in (("waveform", w.waveform), ("frequency_hz", w.frequency_hz),
                                   ("amplitude_vpp", 2 * w.amplitude_v), ("offset_v", w.offset_v),
                                   ("phase_deg", w.phase_deg), ("set_by", "rp-generate")):
                        if k in row:
                            row[k] = val
                rows.append(row)
            result["channels"] = rows

    def _wave_at(self, ch: int) -> signals.Wave | None:
        g = self.gen.get(ch)
        return g["wave"] if g and g["state"] == "on" else None

    def _capture(self, v: dict, chans: list[int], n: int, decimation: int) -> tuple[dict[int, list[float]], float]:
        rate = self.facts["adc_rate_hz"] / decimation
        fs = float(self.facts["adc_full_scale_v"])
        data = {ch: signals.samples(self._wave_at(ch), n, rate, fs, seed=ch) for ch in chans}
        return data, rate

    def _write_out(self, result: dict, v: dict, data: dict[int, list[float]], rate: float, decimation: int) -> None:
        out = v.get("out")
        if not out:
            result["files"] = []
            return
        if posixpath.dirname(out) not in self.dirs:
            raise ToolFail(2, "E_PARAM", f"The directory of {out} does not exist", "Create it first.",
                           {"option": "out", "value": out})
        fmt = v.get("format") or ("csv" if out.endswith(".csv") else "bin")
        if fmt == "csv":
            blob = signals.write_csv(data, rate)
        else:
            blob = signals.write_bin(data, rate, self.facts["adc_rate_hz"], decimation, self.facts["adc_bits"],
                                     float(self.facts["adc_full_scale_v"]), time.time_ns())
        self.files[out] = blob
        result["files"] = [{"path": out, "format": fmt, "size_bytes": len(blob),
                            "sha256": hashlib.sha256(blob).hexdigest() if v.get("sha256") else None}]

    def _write_blob(self, result: dict, tool: str, v: dict) -> None:
        """--out of rp-la, bode, rp-spectrum and extension tools: a small file in the run directory (content is not checked)."""
        out = v["out"]
        if posixpath.dirname(out) not in self.dirs:
            raise ToolFail(2, "E_PARAM", f"The directory of {out} does not exist", "Create it first.",
                           {"option": "out", "value": out})
        blob = f"mock {tool} data\n".encode() * 16
        result["files"] = [{"path": out, "format": v.get("format") or posixpath.splitext(out)[1].lstrip("."),
                            "size_bytes": len(blob),
                            "sha256": hashlib.sha256(blob).hexdigest() if v.get("sha256") else None}]
        self.files[out] = blob

    def _acquire(self, result: dict, v: dict) -> None:
        n = int(_num(v.get("samples", "16384")))
        dec = int(_num(v.get("decimation", "1")))
        chans = _channels(v.get("channel"), self.facts["adc_channels"])
        data, rate = self._capture(v, chans, n, dec)
        cap = result.get("capture", {})
        cap.update({"samples": n, "decimation": dec, "rate_hz": rate})
        template = result["channels"][0] if result.get("channels") else {}
        rows = []
        for ch in chans:
            row = copy.deepcopy(template)
            row.update({"channel": ch, "gain": "lv", "coupling": "dc"})
            _fill_stats(row, data[ch], rate)
            rows.append(row)
        result["channels"] = rows
        self._write_out(result, v, data, rate, dec)

    def _measure(self, result: dict, v: dict) -> None:
        ch = int(v.get("channel", "1"))
        freq, vpp = _num(v.get("freq", "1000")), _num(v.get("amplitude", "1"))
        wave = signals.Wave(v.get("wave", "sine"), freq, vpp / 2, _num(v.get("offset", "0")), _num(v.get("phase", "0")))
        saved = self.gen.get(ch)
        self.gen[ch] = {"wave": wave, "state": "on"}
        try:
            n = int(_num(v.get("samples", "16384")))
            periods = int(_num(v.get("periods", "10")))
            dec = 1
            while dec < 65536 and n * dec / self.facts["adc_rate_hz"] < periods / max(freq, 1e-9):
                dec *= 2
            inputs = _channels(v.get("input"), self.facts["adc_channels"])
            data, rate = self._capture(v, inputs, n, dec)
        finally:
            if v.get("keep"):
                pass
            elif saved is None:
                self.gen.pop(ch, None)
            else:
                self.gen[ch] = saved
        st = result.get("stimulus", {})
        st.update({"channel": ch, "waveform": wave.waveform, "frequency_hz": freq, "amplitude_vpp": vpp,
                   "offset_v": wave.offset_v, "phase_deg": wave.phase_deg, "kept": bool(v.get("keep"))})
        cap = result.get("capture", {})
        cap.update({"samples": n, "decimation": dec, "rate_hz": rate, "window_periods": periods})
        template = result["inputs"][0] if result.get("inputs") else {}
        rows = []
        for i in inputs:
            row = copy.deepcopy(template)
            row.update({"channel": i})
            _fill_stats(row, data[i], rate)
            amp = row.get("peak_to_peak_v", 0.0) / 2
            row.update({"amplitude_v": amp, "gain": amp / (vpp / 2) if vpp else 0.0, "phase_deg": 0.0,
                        "phase_shift_deg": 0.0, "delay_s": 0.0})
            row["gain_db"] = 20 * math.log10(row["gain"]) if row["gain"] > 0 else -200.0
            rows.append(row)
        result["inputs"] = rows
        self._write_out(result, v, data, rate, dec)


def parse_args(d: dict, args: list[str]) -> tuple[str | None, dict]:
    """The action and the option values (strings; True for flags) of a command line."""
    forms = {}
    for o in d["options"]:
        for f in o["forms"]:
            forms[f] = o
    action = None
    values: dict[str, Any] = {}
    positional: list[str] = []
    after_dd = False
    for a in args:
        if after_dd or not a.startswith("-") or _is_number(a):
            positional.append(a)
            continue
        if a == "--":
            after_dd = True
            continue
        act = next((x for x in d["actions"] if a in x["forms"]), None)
        if act is not None:
            action = act["name"]
            continue
        name, sep, value = a.partition("=")
        o = forms.get(name)
        if o is None:
            raise ToolFail(2, "E_PARAM", f"Unknown option {name}", f"See {d['tool']} --help.", {"option": name})
        if not sep:
            value = True
        _check_range(o, value)
        if o["repeatable"]:
            values.setdefault(o["name"], []).append(value)
        else:
            values[o["name"]] = value
    if action is None:
        action = next((x["name"] for x in d["actions"] if x["default"]), None)
    if positional:
        values["_args"] = positional
    return action, values


def _check_range(o: dict, value: Any) -> None:
    if value is True or o["type"] not in ("int", "uint", "float", "size", "duration"):
        if o["type"] == "enum" and o["enum"] and value is not True and value not in o["enum"]:
            raise ToolFail(2, "E_PARAM", f"Value {value} of --{o['name']} is not one of {', '.join(o['enum'])}",
                           "Use one of the listed values.", {"option": o["name"], "value": value})
        return
    if o["type"] == "duration" and value == "inf":
        return
    try:
        number = _seconds(value) if o["type"] == "duration" else _num(value)
    except ValueError:
        raise ToolFail(2, "E_PARAM", f"Value {value} of --{o['name']} is not a number", "Give a number.",
                       {"option": o["name"], "value": value}) from None
    lo, hi = o["minimum"], o["maximum"]
    if (lo is not None and number < lo) or (hi is not None and number > hi):
        raise ToolFail(3, "E_RANGE", f"Value {value} of --{o['name']} is out of range [{lo}..{hi}]",
                       "The value is out of range for this board model: see details.range.",
                       {"option": o["name"], "value": value, "parsed": number, "range": {"min": lo, "max": hi}})


def _is_number(text: str) -> bool:
    try:
        float(text)
        return True
    except ValueError:
        return False


def _num(text: Any) -> float:
    if isinstance(text, (int, float)):
        return float(text)
    s = str(text).strip()
    if s and s[-1] in _SI and _is_number(s[:-1]):
        return float(s[:-1]) * _SI[s[-1]]
    return float(s)


def _seconds(text: Any) -> float:
    s = str(text).strip()
    for suffix, mult in (("ms", 1e-3), ("us", 1e-6), ("min", 60.0), ("h", 3600.0), ("s", 1.0)):
        if s.endswith(suffix) and _is_number(s[: -len(suffix)]):
            return float(s[: -len(suffix)]) * mult
    return float(s)


def _channels(value: Any, count: int) -> list[int]:
    if value is None:
        return list(range(1, count + 1))
    items = value if isinstance(value, list) else [value]
    out: list[int] = []
    for it in items:
        if it == "all":
            return list(range(1, count + 1))
        out.append(int(it))
    return sorted(set(out))


def _fill_stats(row: dict, volts: list[float], rate: float) -> None:
    s = signals.summary(volts, rate)
    for k, val in s.items():
        if k in row or k in ("frequency_hz",):
            row[k] = val
    if "clipped_samples" in row:
        row["clipped_samples"] = 0
    if "preview" in row:
        bins = 200
        step = max(1, len(volts) // bins)
        mins = [min(volts[i:i + step]) for i in range(0, len(volts), step)][:bins]
        maxs = [max(volts[i:i + step]) for i in range(0, len(volts), step)][:bins]
        row["preview"] = {"min_v": mins, "max_v": maxs, "bin_s": step / rate}


def synth_result(d: dict, action: str | None) -> dict:
    """A result with every declared field of the action: the minimal valid object."""
    root: dict = {}
    for f in d["result_fields"]:
        if f["action"] is not None and f["action"] != action:
            continue
        _put(root, f["path"].split("."), _SAMPLE.get(f["type"]))
    return root


def _put(node: Any, parts: list[str], value: Any) -> None:
    head, rest = parts[0], parts[1:]
    is_array = head.endswith("[]")
    key = head[:-2] if is_array else head
    if is_array:
        arr = node.setdefault(key, [])
        if not rest:
            if not arr:
                arr.append(value)
            return
        if not arr:
            arr.append({})
        _put(arr[0], rest, value)
    elif rest:
        _put(node.setdefault(key, {}), rest, value)
    else:
        node.setdefault(key, value)


def _fill_profiles(result: dict, facts: dict) -> None:
    def setp(path: str, value: Any) -> None:
        node = result
        parts = path.split(".")
        for p in parts[:-1]:
            if not isinstance(node.get(p), dict):
                return
            node = node[p]
        if parts[-1] in node:
            node[parts[-1]] = value

    setp("board.model_id", facts["model_id"])
    setp("board.name", facts["model_name"])
    setp("board.eeprom_model", facts["model_enum"])
    setp("board.eeprom_valid", True)
    setp("fpga.version", "mock")
    setp("fast_adc.channels", facts["adc_channels"])
    setp("fast_adc.rate_hz", facts["adc_rate_hz"])
    setp("fast_adc.bits", facts["adc_bits"])
    setp("fast_adc.full_scale_v", float(facts["adc_full_scale_v"]))
    setp("fast_dac.channels", facts["dac_channels"] if facts["dac_present"] else 0)
    setp("fast_dac.rate_hz", facts["dac_rate_hz"])
    setp("fast_dac.gen_min_hz", facts["gen_min_hz"])
    setp("fast_dac.gen_max_hz", facts["gen_max_hz"])
    setp("gpio.n", facts["gpio_n"])
    setp("gpio.p", facts["gpio_p"])
    fs = result.get("fast_dac", {})
    if isinstance(fs, dict) and "out_full_scale_v" in fs:
        fs["out_full_scale_v"] = [float(v) for v in facts["dac_out_full_scale_v"]]


def _error_env(tool: str, code: int, name: str, message: str, remedy: str, details: dict) -> dict:
    return {"schema": "rp-cli/1", "tool": tool, "ok": False,
            "error": {"code": code, "name": name, "message": message, "remedy": remedy, "details": details},
            "warnings": []}


def _line(env: dict, elapsed: float = 0.001) -> str:
    env = dict(env, elapsed_s=round(max(elapsed, 0.0), 6))
    return json.dumps(env, separators=(",", ":")) + "\n"
