"""Read the data files of a run on the host (design 3.10): BIN v1 and CSV of the rp-cli tools.

BIN v1 (streaming_manager common_lib/bin_lib/bin_format.h), little-endian: FileHeader 64 B, a
ChannelEntry of 32 B per channel, then blocks (BlockHeader 48 B + data padded to 8 bytes). Sample
types INT8, INT16, FLOAT32 are read; the GPIO word types and RLE channels are refused (E_UNSUPPORTED
for the caller). With CHANNEL_FLAG_SCALE: volts = sample * voltsPerCount + offsetV; a FLOAT32 channel
without it is taken as volts; an integer channel without it stays in counts.

CSV (files.h): a head of column names with unit suffixes ("time_s,ch1_v,ch2_v"), comma, dot decimal.
"""

from __future__ import annotations

import array
import math
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

FILE_MAGIC = b"RPSTREAM"
BLOCK_MAGIC = 0x4B425052
INT8, INT16, FLOAT32, GPIO_IN_WORD, GPIO_OUT_WORD = 1, 2, 3, 4, 5
CHANNEL_FLAG_RLE = 0x0001
CHANNEL_FLAG_SCALE = 0x0002
SOURCES = {1: "adc", 2: "dac", 3: "gpio_in", 4: "gpio_out"}
_TYPECODE = {INT8: ("b", 1), INT16: ("h", 2), FLOAT32: ("f", 4)}

_FILE = struct.Struct("<8sHHBBHQIIq24s")
_CHANNEL = struct.Struct("<BBHBBHff16s")
_BLOCK = struct.Struct("<IBBHIIQQQQ")


class FileFormatError(ValueError):
    """The file is not one this reader takes (bad magic, a truncated block, an unsupported type)."""


@dataclass
class Channel:
    id: int
    name: str                 # "ch1"
    unit: str                 # "V" or "counts"
    values: list[float] = field(default_factory=list)


@dataclass
class DataFile:
    format: str               # "bin" or "csv"
    rate_hz: float | None
    channels: list[Channel]
    source: str | None = None
    start_time_ns: int | None = None
    lost_samples: int = 0

    def channel(self, ch: int | str) -> Channel | None:
        key = str(ch)
        for c in self.channels:
            if str(c.id) == key or c.name == key:
                return c
        return None


def read(path: Path | str, fmt: str | None = None) -> DataFile:
    p = Path(path)
    data = p.read_bytes()
    if fmt is None:
        fmt = "bin" if data[:8] == FILE_MAGIC else ("csv" if p.suffix.lower() == ".csv" else p.suffix.lstrip("."))
    if fmt == "bin":
        return read_bin(data)
    if fmt == "csv":
        return read_csv(data.decode("utf-8", errors="replace"))
    raise FileFormatError(f"{p.name}: format {fmt!r} is not read on the host (bin and csv are)")


def read_bin(data: bytes) -> DataFile:
    if len(data) < _FILE.size or data[:8] != FILE_MAGIC:
        raise FileFormatError("not a BIN file (no RPSTREAM magic)")
    _m, version, header_size, source, nch, _flags, clock, dec, _r, start, _ = _FILE.unpack_from(data, 0)
    if version != 1:
        raise FileFormatError(f"BIN version {version} (this reader takes 1)")
    if header_size < _FILE.size + nch * _CHANNEL.size or header_size > len(data):
        raise FileFormatError("the header size does not fit the channel table")
    table = []
    for i in range(nch):
        cid, stype, flags, _bits, _gain, _r, vpc, off, _ = _CHANNEL.unpack_from(data, _FILE.size + i * _CHANNEL.size)
        if stype in (GPIO_IN_WORD, GPIO_OUT_WORD) or flags & CHANNEL_FLAG_RLE:
            raise FileFormatError(f"channel {cid}: GPIO words and RLE are not read on the host")
        if stype not in _TYPECODE:
            raise FileFormatError(f"channel {cid}: unknown sample type {stype}")
        scaled = bool(flags & CHANNEL_FLAG_SCALE)
        unit = "V" if (scaled or stype == FLOAT32) else "counts"
        table.append((cid, stype, scaled, vpc, off, Channel(cid, f"ch{cid}", unit)))
    lost = 0
    pos = header_size
    while pos < len(data):
        if pos + _BLOCK.size > len(data):
            raise FileFormatError(f"truncated block header at byte {pos}")
        bm, index, _r, _f, size, _tc, n, blost, _wait, _p = _BLOCK.unpack_from(data, pos)
        if bm != BLOCK_MAGIC:
            raise FileFormatError(f"bad block magic at byte {pos}")
        if index >= len(table):
            raise FileFormatError(f"block at byte {pos}: channel index {index} of {len(table)}")
        cid, stype, scaled, vpc, off, ch = table[index]
        code, width = _TYPECODE[stype]
        start_data = pos + _BLOCK.size
        if size != n * width or start_data + size > len(data):
            raise FileFormatError(f"block at byte {pos}: {size} bytes for {n} samples, or truncated")
        arr = array.array(code)
        arr.frombytes(data[start_data:start_data + size])
        if sys.byteorder != "little":
            arr.byteswap()
        if scaled:
            k, b = float(vpc), float(off)
            ch.values.extend(v * k + b for v in arr)
        else:
            ch.values.extend(float(v) for v in arr)
        lost += blost
        pos = start_data + size + (8 - size % 8) % 8
    rate = clock / dec if dec else float(clock) or None
    return DataFile("bin", rate, [t[5] for t in table], SOURCES.get(source), start or None, lost)


def read_csv(text: str) -> DataFile:
    lines = [ln for ln in text.splitlines() if ln.strip()]
    if not lines:
        raise FileFormatError("empty CSV")
    head = [h.strip() for h in lines[0].split(",")]
    cols: list[list[float]] = [[] for _ in head]
    for n, ln in enumerate(lines[1:], 2):
        parts = ln.split(",")
        if len(parts) != len(head):
            raise FileFormatError(f"CSV line {n}: {len(parts)} values for {len(head)} columns")
        for i, v in enumerate(parts):
            try:
                cols[i].append(float(v))
            except ValueError:
                raise FileFormatError(f"CSV line {n}: {v!r} is not a number") from None
    rate = None
    channels: list[Channel] = []
    for i, name in enumerate(head):
        base, _, unit = name.rpartition("_")
        if not base:
            base, unit = name, ""
        if base == "time" and len(cols[i]) >= 2:
            dt = (cols[i][-1] - cols[i][0]) / (len(cols[i]) - 1)
            rate = 1.0 / dt if dt > 0 and math.isfinite(dt) else None
            continue
        digits = "".join(c for c in base if c.isdigit())
        cid = int(digits) if digits else i
        channels.append(Channel(cid, base, "V" if unit.lower() == "v" else (unit or "counts"), cols[i]))
    return DataFile("csv", rate, channels)
