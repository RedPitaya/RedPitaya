"""Signals of the mock board: samples, BIN v1 / CSV files as rp-acquire writes them, and the summary.

BIN v1 (streaming_manager common_lib/bin_lib/bin_format.h), little-endian:
  FileHeader 64 B: magic "RPSTREAM", version u16 = 1, headerSize u16, source u8 (1 ADC), channels u8,
    flags u16, clock u64, decimation u32, reserved u32, startTime i64 (ns), reserved 24 B;
  ChannelEntry 32 B each: id u8, sampleType u8 (2 INT16), flags u16 (SCALE|CALIBRATED), adcBits u8,
    gain u8 (1 LV), reserved u16, voltsPerCount f32, offsetV f32, reserved 16 B;
  per channel a block: BlockHeader 48 B (magic "RPBK" = 0x4B425052, channel index u8, reserved u8,
    flags u16, dataSize u32, triggerCount u32, samples u64, lost u64, wait u64, position u64), then the
    data padded to 8 bytes.
"""

from __future__ import annotations

import math
import random
import struct
from dataclasses import dataclass

FILE_MAGIC = b"RPSTREAM"
BLOCK_MAGIC = 0x4B425052
SOURCE_ADC = 1
INT16 = 2
CHANNEL_FLAG_SCALE = 0x0002
CHANNEL_FLAG_CALIBRATED = 0x0004
GAIN_LV = 1

_FILE = struct.Struct("<8sHHBBHQIIq24s")
_CHANNEL = struct.Struct("<BBHBBHff16s")
_BLOCK = struct.Struct("<IBBHIIQQQQ")
assert _FILE.size == 64 and _CHANNEL.size == 32 and _BLOCK.size == 48


@dataclass
class Wave:
    """What an output generates (the mock loops OUTn to INn)."""
    waveform: str = "sine"
    frequency_hz: float = 1000.0
    amplitude_v: float = 0.0     # peak (rp-generate --amplitude is the peak voltage)
    offset_v: float = 0.0
    phase_deg: float = 0.0

    def value(self, t: float) -> float:
        x = 2 * math.pi * self.frequency_hz * t + math.radians(self.phase_deg)
        frac = (self.frequency_hz * t + self.phase_deg / 360.0) % 1.0
        a = self.amplitude_v
        if self.waveform == "square":
            v = a if frac < 0.5 else -a
        elif self.waveform == "triangle":
            v = a * (4 * abs(frac - 0.5) - 1)
        elif self.waveform == "ramp_up":
            v = a * (2 * frac - 1)
        elif self.waveform == "ramp_down":
            v = a * (1 - 2 * frac)
        elif self.waveform == "dc":
            v = a
        elif self.waveform == "dc_neg":
            v = -a
        else:
            v = a * math.sin(x)
        return v + self.offset_v


def samples(wave: Wave | None, n: int, rate_hz: float, full_scale_v: float, noise_v: float = 0.001,
            seed: int = 1) -> list[float]:
    rng = random.Random(seed)
    out = []
    for i in range(n):
        v = (wave.value(i / rate_hz) if wave else 0.0) + rng.gauss(0.0, noise_v)
        out.append(max(-full_scale_v, min(full_scale_v, v)))
    return out


def to_counts(volts: list[float], bits: int, full_scale_v: float) -> tuple[list[int], float]:
    vpc = full_scale_v / (1 << (bits - 1))
    lo, hi = -(1 << (bits - 1)), (1 << (bits - 1)) - 1
    return [max(lo, min(hi, round(v / vpc))) for v in volts], vpc


def write_bin(channels: dict[int, list[float]], rate_hz: float, clock_hz: int, decimation: int, bits: int,
              full_scale_v: float, start_ns: int = 0) -> bytes:
    ids = sorted(channels)
    header_size = _FILE.size + _CHANNEL.size * len(ids)
    out = bytearray(_FILE.pack(FILE_MAGIC, 1, header_size, SOURCE_ADC, len(ids), 0, clock_hz, decimation, 0,
                               start_ns, bytes(24)))
    counts = {}
    for cid in ids:
        c, vpc = to_counts(channels[cid], bits, full_scale_v)
        counts[cid] = c
        out += _CHANNEL.pack(cid, INT16, CHANNEL_FLAG_SCALE | CHANNEL_FLAG_CALIBRATED, bits, GAIN_LV, 0,
                             vpc, 0.0, bytes(16))
    for index, cid in enumerate(ids):
        data = struct.pack(f"<{len(counts[cid])}h", *counts[cid])
        out += _BLOCK.pack(BLOCK_MAGIC, index, 0, 0, len(data), 1, len(counts[cid]), 0, 0, 0)
        out += data + bytes((8 - len(data) % 8) % 8)
    return bytes(out)


def read_bin(data: bytes) -> dict:
    """The inverse of write_bin (INT16 blocks): {'rate_hz', 'channels': {id: [volts]}}."""
    magic, version, header_size, _src, nch, _flags, clock, dec, _r, _start, _ = _FILE.unpack_from(data, 0)
    if magic != FILE_MAGIC or version != 1:
        raise ValueError("not a BIN v1 file")
    table = []
    for i in range(nch):
        cid, stype, _f, _bits, _gain, _r, vpc, off, _ = _CHANNEL.unpack_from(data, _FILE.size + i * _CHANNEL.size)
        table.append((cid, stype, vpc, off))
    chans: dict[int, list[float]] = {cid: [] for cid, *_ in table}
    pos = header_size
    while pos + _BLOCK.size <= len(data):
        bm, index, _r, _f, size, _tc, n, _lost, _wait, _p = _BLOCK.unpack_from(data, pos)
        if bm != BLOCK_MAGIC:
            raise ValueError(f"bad block at {pos}")
        cid, stype, vpc, off = table[index]
        if stype != INT16:
            raise ValueError("only INT16 blocks are read here")
        vals = struct.unpack_from(f"<{n}h", data, pos + _BLOCK.size)
        chans[cid].extend(v * vpc + off for v in vals)
        pos += _BLOCK.size + size + (8 - size % 8) % 8
    return {"rate_hz": clock / dec if dec else float(clock), "channels": chans}


def write_csv(channels: dict[int, list[float]], rate_hz: float) -> bytes:
    ids = sorted(channels)
    lines = [",".join(["time_s"] + [f"ch{c}_v" for c in ids])]
    n = len(channels[ids[0]]) if ids else 0
    for i in range(n):
        lines.append(",".join([f"{i / rate_hz:.9g}"] + [f"{channels[c][i]:.9g}" for c in ids]))
    return ("\n".join(lines) + "\n").encode()


def summary(volts: list[float], rate_hz: float) -> dict:
    """The fields of stats.h (a simpler crossing count: level = middle, hysteresis 10 % of pk-pk)."""
    n = len(volts)
    lo, hi = min(volts), max(volts)
    mean = sum(volts) / n
    rms = math.sqrt(sum(v * v for v in volts) / n)
    ac = math.sqrt(max(0.0, rms * rms - mean * mean))
    level = (lo + hi) / 2
    hyst = 0.1 * (hi - lo)
    rising, falling, state, cross = 0, 0, volts[0] > level, []
    for i, v in enumerate(volts):
        if not state and v > level + hyst / 2:
            state, rising = True, rising + 1
            cross.append(i)
        elif state and v < level - hyst / 2:
            state, falling = False, falling + 1
    freq = None
    periods = max(0, len(cross) - 1)
    if periods >= 1 and hi - lo > 0.01:
        freq = periods * rate_hz / (cross[-1] - cross[0])
    return {"samples": n, "min_v": lo, "max_v": hi, "mean_v": mean, "rms_v": rms, "ac_rms_v": ac,
            "peak_to_peak_v": hi - lo, "level_v": level, "hysteresis_v": hyst, "rising_edges": rising,
            "falling_edges": falling, "frequency_hz": freq, "periods": periods}
