"""Measurements and verdicts on the host (design 3.10): the algorithms of rp-api/api-cli stats.cpp.

summarize(): levels and moments, then crossings with hysteresis: level = middle of min..max (or a given
level), hysteresis = 10 % of peak-to-peak, the band kept inside the signal; a confirmed crossing is
interpolated between the last sample on the other side of the level and the next one. Frequency =
whole periods between the first and the last rising crossing; period jitter = standard deviation of
the periods (3 crossings or more); duty = time above the level over the whole periods.

delay_s(): the time from the rising crossings of one channel to the next rising crossing of another,
averaged and wrapped into [-T/2, T/2) of the mean period of the first.

compare(): checks of measured metrics (or fields of the tool result) against reference values with an
absolute or relative tolerance -> pass / fail / inconclusive with reasons.
"""

from __future__ import annotations

import math
from typing import Any

METRICS = ("frequency_hz", "peak_to_peak_v", "rms_v", "ac_rms_v", "mean_v", "min_v", "max_v", "duty_pct",
           "rising_edges", "falling_edges", "periods", "period_jitter_s", "samples")
HYSTERESIS_FRACTION = 0.1
PREVIEW_BINS = 200


def summarize(x: list[float], rate_hz: float | None, level: float | None = None,
              hysteresis_fraction: float = HYSTERESIS_FRACTION, preview_bins: int = PREVIEW_BINS) -> dict:
    n = len(x)
    r: dict[str, Any] = {"samples": n}
    if n == 0:
        return r
    lo, hi = min(x), max(x)
    mean = math.fsum(x) / n
    var = max(0.0, math.fsum((v - mean) ** 2 for v in x) / n)
    r.update({"min_v": lo, "max_v": hi, "mean_v": mean, "peak_to_peak_v": hi - lo, "ac_rms_v": math.sqrt(var),
              "rms_v": math.sqrt(mean * mean + var)})
    bins = min(preview_bins, n)
    if bins > 0:
        mins, maxs = [], []
        for b in range(bins):
            seg = x[b * n // bins:(b + 1) * n // bins]
            mins.append(min(seg))
            maxs.append(max(seg))
        r["preview"] = {"min_v": mins, "max_v": maxs, "bin_s": (n / bins / rate_hz) if rate_hz else None}
    lvl = level if level is not None else (lo + hi) / 2
    hyst = hysteresis_fraction * (hi - lo)
    r.update({"level_v": lvl, "hysteresis_v": hyst, "rising_edges": 0, "falling_edges": 0, "periods": None,
              "frequency_hz": None, "period_jitter_s": None, "duty_pct": None})
    if hi - lo <= 0:
        return r
    rises, falls = crossings(x, lvl, hyst, lo, hi)
    r["rising_edges"], r["falling_edges"] = len(rises), len(falls)
    r["_rises"] = rises
    if len(rises) >= 2 and rate_hz:
        span = rises[-1] - rises[0]
        periods = len(rises) - 1
        r["periods"] = periods
        r["frequency_hz"] = periods * rate_hz / span
        if len(rises) >= 3:
            mp = span / periods
            acc = math.fsum((rises[i] - rises[i - 1] - mp) ** 2 for i in range(1, len(rises)))
            r["period_jitter_s"] = math.sqrt(acc / periods) / rate_hz
        high, f = 0.0, 0
        for i in range(len(rises) - 1):
            while f < len(falls) and falls[f] <= rises[i]:
                f += 1
            end = falls[f] if f < len(falls) and falls[f] < rises[i + 1] else rises[i + 1]
            high += end - rises[i]
        r["duty_pct"] = 100.0 * high / span
    return r


def crossings(x: list[float], level: float, hyst: float, lo: float, hi: float) -> tuple[list[float], list[float]]:
    """Rising and falling crossings of `level` (moments in samples, interpolated), with hysteresis."""
    up = min(level + hyst / 2, (level + hi) / 2)
    down = max(level - hyst / 2, (level + lo) / 2)

    def at(i0: int) -> float:
        a, c = x[i0], x[i0 + 1]
        return float(i0) if c == a else i0 + (level - a) / (c - a)

    rises: list[float] = []
    falls: list[float] = []
    state = 0  # 0 unknown, -1 low, 1 high
    for i, v in enumerate(x):
        if state != 1:
            if v >= up:
                if state == -1:
                    j = i
                    while j > 0 and x[j - 1] >= level:
                        j -= 1
                    if j > 0:
                        rises.append(at(j - 1))
                state = 1
            elif state == 0 and v <= down:
                state = -1
        elif v <= down:
            j = i
            while j > 0 and x[j - 1] < level:
                j -= 1
            if j > 0:
                falls.append(at(j - 1))
            state = -1
    return rises, falls


def delay_s(rises_a: list[float], rises_b: list[float], rate_hz: float | None) -> float | None:
    """Mean time from a rising crossing of A to the next one of B, wrapped into [-T/2, T/2)."""
    if not rate_hz or len(rises_a) < 2 or not rises_b:
        return None
    period = (rises_a[-1] - rises_a[0]) / (len(rises_a) - 1)
    if period <= 0:
        return None
    diffs = []
    j = 0
    for t in rises_a:
        while j < len(rises_b) and rises_b[j] < t:
            j += 1
        if j == len(rises_b):
            break
        d = (rises_b[j] - t) % period
        diffs.append(d - period if d >= period / 2 else d)
    if not diffs:
        return None
    # average on the circle so that values near +-T/2 do not cancel
    ang = [2 * math.pi * d / period for d in diffs]
    mean = math.atan2(math.fsum(math.sin(a) for a in ang), math.fsum(math.cos(a) for a in ang))
    d = mean / (2 * math.pi) * period
    if d >= period / 2:
        d -= period
    return d / rate_hz


def public(summary: dict) -> dict:
    return {k: v for k, v in summary.items() if not k.startswith("_")}


# --- verdicts ---------------------------------------------------------------------------------

def lookup(doc: Any, path: str) -> Any:
    """A field of a document by a dotted path; 'inputs[1].gain' or 'channels[0].frequency_hz'."""
    node = doc
    for part in path.split("."):
        name, _, idx = part.partition("[")
        if name:
            if not isinstance(node, dict) or name not in node:
                raise KeyError(path)
            node = node[name]
        if idx:
            try:
                i = int(idx.rstrip("]"))
            except ValueError:
                raise KeyError(path) from None
            if not isinstance(node, list) or not -len(node) <= i < len(node):
                raise KeyError(path)
            node = node[i]
    return node


def check(name: str, measured: Any, value: float, tol_abs: float | None, tol_rel: float | None) -> dict:
    item: dict[str, Any] = {"check": name, "measured": measured, "expected": value,
                            "tol_abs": tol_abs, "tol_rel": tol_rel}
    if measured is None or isinstance(measured, bool) or not isinstance(measured, (int, float)) \
            or not math.isfinite(measured):
        item.update(result="inconclusive", reason=f"{name}: no numeric value measured")
        return item
    allowed = 0.0
    if tol_abs is not None:
        allowed = max(allowed, abs(tol_abs))
    if tol_rel is not None:
        allowed = max(allowed, abs(tol_rel) * abs(value))
    err = measured - value
    item["error"] = err
    item["allowed"] = allowed
    ok = abs(err) <= allowed * (1 + 1e-12)
    item["result"] = "pass" if ok else "fail"
    item["reason"] = (f"{name} = {measured:.6g}, expected {value:.6g} +- {allowed:.3g}"
                      + ("" if ok else f" (off by {err:+.3g})"))
    return item


def verdict(items: list[dict]) -> dict:
    if not items:
        return {"verdict": "inconclusive", "reasons": ["no checks"], "checks": []}
    if any(i["result"] == "fail" for i in items):
        v = "fail"
    elif any(i["result"] == "inconclusive" for i in items):
        v = "inconclusive"
    else:
        v = "pass"
    reasons = [i["reason"] for i in items if i["result"] != "pass"] or [f"{len(items)} check(s) passed"]
    return {"verdict": v, "reasons": reasons, "checks": items}
