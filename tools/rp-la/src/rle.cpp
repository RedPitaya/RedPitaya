/**
 * @brief RLE words of the logic analyzer: summary, changes, VCD, CSV.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rle.h"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace latool {

auto lineName(int line) -> std::string {
    return "DIN" + std::to_string(line);
}

auto pinName(int line) -> std::string {
    return "DIO" + std::to_string(line) + "_P";
}

auto lineIndex(const std::string& name) -> std::optional<int> {
    std::string u;
    for (const char c : name) {
        u += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    for (int i = 0; i < kLines; ++i) {
        if (u == lineName(i) || u == pinName(i)) {
            return i;
        }
    }
    return std::nullopt;
}

auto samplesOf(const uint8_t* words, size_t bytes) -> uint64_t {
    uint64_t n = 0;
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        n += uint64_t(words[i]) + 1;
    }
    return n;
}

auto forEachChange(const uint8_t* words, size_t bytes, const std::function<void(uint64_t, uint8_t)>& change) -> void {
    uint64_t sample = 0;
    bool first = true;
    uint8_t value = 0;
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        const uint8_t v = words[i + 1];
        if (first || v != value) {
            change(sample, v);
            value = v;
            first = false;
        }
        sample += uint64_t(words[i]) + 1;
    }
}

auto LineSummary::periodSamples() const -> std::optional<double> {
    if (rising < 2 || !firstRising || !lastRising) {
        return std::nullopt;
    }
    return double(*lastRising - *firstRising) / double(rising - 1);
}

auto summarize(const uint8_t* words, size_t bytes) -> CaptureSummary {
    CaptureSummary s;
    uint64_t sample = 0;
    bool first = true;
    uint8_t value = 0;
    for (size_t i = 0; i + 1 < bytes; i += 2) {
        const uint64_t count = uint64_t(words[i]) + 1;
        const uint8_t v = words[i + 1];
        for (int l = 0; l < kLines; ++l) {
            auto& line = s.lines[l];
            const int bit = (v >> l) & 1;
            if (first) {
                line.first = bit;
            } else if (bit != ((value >> l) & 1)) {
                if (!line.firstEdge) {
                    line.firstEdge = sample;
                }
                line.lastEdge = sample;
                if (bit != 0) {
                    ++line.rising;
                    if (!line.firstRising) {
                        line.firstRising = sample;
                    }
                    line.lastRising = sample;
                } else {
                    ++line.falling;
                }
            }
            if (bit != 0) {
                line.highSamples += count;
            }
            line.last = bit;
        }
        value = v;
        first = false;
        sample += count;
    }
    s.samples = sample;
    return s;
}

namespace {

// VCD identifiers: one printable character each
constexpr char kIds[kLines + 1] = {'!', '"', '#', '$', '%', '&', '\'', '(', ')'};
constexpr char kTriggerId = kIds[kLines];

auto picoseconds(uint64_t sample, double rateHz) -> unsigned long long {
    return static_cast<unsigned long long>(std::llround(double(sample) * 1e12 / rateHz));
}

auto number(double v) -> std::string {
    char b[40];
    std::snprintf(b, sizeof(b), "%.9g", v);
    return b;
}

}  // namespace

auto writeVcd(const uint8_t* words, size_t bytes, double rateHz, uint64_t triggerSample, const std::string& comment,
              const std::function<void(const std::string&)>& put) -> void {
    std::string head = "$comment " + comment + " $end\n$timescale 1ps $end\n$scope module la $end\n";
    for (int l = 0; l < kLines; ++l) {
        head += std::string("$var wire 1 ") + kIds[l] + " " + lineName(l) + " $end\n";
    }
    head += std::string("$var wire 1 ") + kTriggerId + " trigger $end\n$upscope $end\n$enddefinitions $end\n";
    put(head);
    std::string buf;
    uint8_t previous = 0;
    bool first = true;
    bool triggerDone = false;
    const auto flush = [&] {
        if (buf.size() > (1u << 16)) {
            put(buf);
            buf.clear();
        }
    };
    const auto marker = [&](uint64_t at) {
        buf += "#" + std::to_string(picoseconds(at, rateHz)) + "\n1" + kTriggerId + "\n";
        triggerDone = true;
    };
    forEachChange(words, bytes, [&](uint64_t sample, uint8_t v) {
        if (!first && !triggerDone && triggerSample < sample) {
            marker(triggerSample);
        }
        buf += "#" + std::to_string(picoseconds(sample, rateHz)) + "\n";
        if (first) {
            buf += "$dumpvars\n";
        }
        for (int l = 0; l < kLines; ++l) {
            const int bit = (v >> l) & 1;
            if (first || bit != ((previous >> l) & 1)) {
                buf += char('0' + bit);
                buf += kIds[l];
                buf += '\n';
            }
        }
        if (first) {
            buf += std::string(triggerSample == 0 ? "1" : "0") + kTriggerId + "\n$end\n";
            triggerDone = triggerSample == 0;
        } else if (!triggerDone && triggerSample == sample) {
            buf += std::string("1") + kTriggerId + "\n";
            triggerDone = true;
        }
        previous = v;
        first = false;
        flush();
    });
    const uint64_t total = samplesOf(words, bytes);
    if (!first && !triggerDone && triggerSample < total) {
        marker(triggerSample);
    }
    if (!first) {
        buf += "#" + std::to_string(picoseconds(total, rateHz)) + "\n";  // the end of the capture
    }
    put(buf);
}

auto writeChangesCsv(const uint8_t* words, size_t bytes, double rateHz, uint64_t triggerSample, const std::function<void(const std::string&)>& put)
    -> void {
    std::string buf = "time_s,sample";
    for (int l = 0; l < kLines; ++l) {
        buf += ",din" + std::to_string(l);
    }
    buf += "\n";
    forEachChange(words, bytes, [&](uint64_t sample, uint8_t v) {
        buf += number((double(sample) - double(triggerSample)) / rateHz) + "," + std::to_string(sample);
        for (int l = 0; l < kLines; ++l) {
            buf += (v >> l) & 1 ? ",1" : ",0";
        }
        buf += "\n";
        if (buf.size() > (1u << 16)) {
            put(buf);
            buf.clear();
        }
    });
    put(buf);
}

}  // namespace latool
