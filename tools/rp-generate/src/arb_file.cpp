/**
 * @brief The waveform of --arb-file.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "arb_file.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "bin_lib/bin_file.h"
#include "gen_spec.h"
#include "rp-cli/error.h"

namespace gentool {

using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;

namespace {

auto details(const std::string& path) -> Json {
    Json d = Json::object();
    d["option"] = "arb_file";
    d["value"] = path;
    return d;
}

auto tooLong(const std::string& path, uint64_t n, size_t max) -> void {
    Json d = details(path);
    d["samples"] = n;
    d["max"] = static_cast<uint64_t>(max);
    fail(Exit::Range, "The waveform of " + path + " has " + std::to_string(n) + " samples, at most " + std::to_string(max) + " fit", d,
         max == kArbMaxSamples ? "Shorten the file, or play it from the DMA memory with --axi." : "Shorten the file.");
}

auto isBin(const std::string& path) -> bool {
    std::ifstream in(path, std::ios::binary);
    char magic[sizeof(bin_lib::FILE_MAGIC)] = {};
    in.read(magic, sizeof(magic));
    return in && std::memcmp(magic, bin_lib::FILE_MAGIC, sizeof(magic)) == 0;
}

auto readBin(const std::string& path, size_t max) -> std::vector<float> {
    bin_lib::FileReader r;
    if (!r.open(path)) {
        fail(Exit::Param, "Cannot read " + path + " as a BIN file: " + r.error(), details(path));
    }
    if (r.info().channels.empty()) {
        fail(Exit::Param, path + " has no channel", details(path));
    }
    const auto& ch = r.info().channels[0];
    const bool scaled = (ch.flags & bin_lib::CHANNEL_FLAG_SCALE) != 0;
    if (ch.type != bin_lib::SampleType::FLOAT32 && !scaled) {
        fail(Exit::Param, "The samples of " + path + " have no scale to volts", details(path),
             "Write the file with rp-acquire --out (BIN v1 with the scale) or give a CSV in volts.");
    }
    if (ch.type != bin_lib::SampleType::FLOAT32 && ch.type != bin_lib::SampleType::INT16 && ch.type != bin_lib::SampleType::INT8) {
        fail(Exit::Param, "The first channel of " + path + " is not analog samples", details(path));
    }
    const uint64_t n = r.samples(0, false);
    if (n > max) {
        tooLong(path, n, max);
    }
    std::vector<float> v(n);
    if (ch.type == bin_lib::SampleType::FLOAT32) {
        r.read(0, 0, n, v.data(), false);
        if (scaled) {
            for (auto& x : v) {
                x = x * ch.voltsPerCount + ch.offsetV;
            }
        }
    } else if (ch.type == bin_lib::SampleType::INT16) {
        std::vector<int16_t> raw(n);
        r.read(0, 0, n, raw.data(), false);
        std::transform(raw.begin(), raw.end(), v.begin(), [&](int16_t s) { return static_cast<float>(s) * ch.voltsPerCount + ch.offsetV; });
    } else {
        std::vector<int8_t> raw(n);
        r.read(0, 0, n, raw.data(), false);
        std::transform(raw.begin(), raw.end(), v.begin(), [&](int8_t s) { return static_cast<float>(s) * ch.voltsPerCount + ch.offsetV; });
    }
    return v;
}

auto trim(const std::string& s) -> std::string {
    const auto b = s.find_first_not_of(" \t\r");
    if (b == std::string::npos) {
        return {};
    }
    return s.substr(b, s.find_last_not_of(" \t\r") - b + 1);
}

auto readCsv(const std::string& path, size_t max) -> std::vector<float> {
    std::ifstream in(path);
    std::vector<float> v;
    std::string line;
    size_t number = 0;
    while (std::getline(in, line)) {
        ++number;
        const std::string t = trim(line);
        if (t.empty() || t[0] == '#') {
            continue;
        }
        if (t.find_first_of(",;\t") != std::string::npos) {
            Json d = details(path);
            d["line"] = static_cast<uint64_t>(number);
            fail(Exit::Param, path + " line " + std::to_string(number) + ": more than one column", d, "Give one value in volts per line.");
        }
        char* end = nullptr;
        const double x = std::strtod(t.c_str(), &end);
        if (end == t.c_str() || *end != '\0' || !std::isfinite(x)) {
            if (v.empty() && number == 1) {
                continue;  // a header, e.g. "ch1_v"
            }
            Json d = details(path);
            d["line"] = static_cast<uint64_t>(number);
            fail(Exit::Param, path + " line " + std::to_string(number) + ": '" + t + "' is not a number of volts", d);
        }
        if (v.size() == max) {
            uint64_t n = v.size() + 1;
            while (std::getline(in, line)) {
                const std::string u = trim(line);
                n += !u.empty() && u[0] != '#' ? 1 : 0;
            }
            tooLong(path, n, max);
        }
        v.push_back(static_cast<float>(x));
    }
    return v;
}

}  // namespace

auto readArbFile(const std::string& path, size_t maxSamples) -> std::vector<float> {
    if (!std::ifstream(path)) {
        fail(Exit::Io, "Cannot read " + path, details(path));
    }
    auto v = isBin(path) ? readBin(path, maxSamples) : readCsv(path, maxSamples);
    if (v.empty()) {
        fail(Exit::Param, path + " has no samples", details(path));
    }
    return v;
}

auto normalize(const std::vector<float>& volts) -> ArbShape {
    ArbShape s;
    for (const float x : volts) {
        s.peakV = std::max(s.peakV, static_cast<double>(std::fabs(x)));
    }
    if (s.peakV == 0) {
        fail(Exit::Param, "Every sample of the waveform is 0 V", Json::object(), "Use --wave dc with --offset for a level.");
    }
    s.normalized.reserve(volts.size());
    for (const float x : volts) {
        s.normalized.push_back(static_cast<float>(x / s.peakV));
    }
    return s;
}

}  // namespace gentool
