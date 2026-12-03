/**
 * @brief What rp-generate or rp-measure set on an output (see gen_state.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace rp::scope {

namespace {

auto file(int channel, const std::string& root) -> fs::path {
    return fs::path(root) / "run/redpitaya/rp-generate" / ("ch" + std::to_string(channel));
}

auto number(double v) -> std::string {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}

}  // namespace

auto writeState(const ChannelState& s, const std::string& root) -> bool {
    std::ostringstream o;
    const auto str = [&](const char* k, const std::optional<std::string>& v) {
        if (v) {
            std::string one = *v;
            for (char& c : one) {
                c = c == '\n' || c == '\r' ? ' ' : c;
            }
            o << k << "=" << one << "\n";
        }
    };
    const auto num = [&](const char* k, const std::optional<double>& v) {
        if (v) {
            o << k << "=" << number(*v) << "\n";
        }
    };
    const auto flag = [&](const char* k, const std::optional<bool>& v) {
        if (v) {
            o << k << "=" << (*v ? 1 : 0) << "\n";
        }
    };
    o << "channel=" << s.channel << "\nenabled=" << (s.enabled ? 1 : 0) << "\nready=" << (s.ready ? 1 : 0) << "\n";
    str("waveform", s.waveform);
    str("arb", s.arb);
    str("arb_file", s.arbFile);
    num("frequency_hz", s.frequencyHz);
    num("sweep_to_hz", s.sweepToHz);
    str("sweep_mode", s.sweepMode);
    str("sweep_dir", s.sweepDir);
    num("amplitude_vpp", s.amplitudeVpp);
    num("offset_v", s.offsetV);
    num("phase_deg", s.phaseDeg);
    num("duty_pct", s.dutyPct);
    num("rise_time_s", s.riseTimeS);
    num("fall_time_s", s.fallTimeS);
    str("load", s.load);
    str("gain", s.gain);
    str("trigger", s.trigger);
    if (s.burstCount) {
        o << "burst_count=" << *s.burstCount << "\n";
    }
    if (s.burstRepetitions) {
        o << "burst_repetitions=" << *s.burstRepetitions << "\n";
    }
    num("burst_period_s", s.burstPeriodS);
    num("init_level_v", s.initLevelV);
    num("last_level_v", s.lastLevelV);
    flag("hold_last", s.holdLast);
    num("debounce_s", s.debounceS);
    str("trigger_out", s.triggerOut);
    flag("temp_protection", s.tempProtection);
    flag("axi", s.axi);
    flag("calibration", s.calibration);
    str("set_by", s.setBy);
    if (s.setAt) {
        o << "set_at=" << *s.setAt << "\n";
    }
    std::error_code ec;
    const fs::path target = file(s.channel, root);
    fs::create_directories(target.parent_path(), ec);
    const fs::path tmp = target.string() + ".new";
    {
        std::ofstream out(tmp, std::ios::trunc);
        out << o.str();
        if (!out) {
            fs::remove(tmp, ec);
            return false;
        }
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

auto readState(int channel, const std::string& root) -> std::optional<ChannelState> {
    std::ifstream in(file(channel, root));
    if (!in) {
        return std::nullopt;
    }
    std::map<std::string, std::string> kv;
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq != std::string::npos) {
            kv[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }
    ChannelState s;
    s.channel = channel;
    const auto str = [&](const char* k) -> std::optional<std::string> {
        const auto it = kv.find(k);
        return it == kv.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
    const auto num = [&](const char* k) -> std::optional<double> {
        const auto v = str(k);
        if (!v) {
            return std::nullopt;
        }
        try {
            return std::stod(*v);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    };
    const auto whole = [&](const char* k) -> std::optional<uint64_t> {
        const auto v = num(k);
        return v && *v >= 0 ? std::optional<uint64_t>(static_cast<uint64_t>(*v)) : std::nullopt;
    };
    const auto flag = [&](const char* k) -> std::optional<bool> {
        const auto v = str(k);
        return v ? std::optional<bool>(*v == "1") : std::nullopt;
    };
    s.enabled = str("enabled").value_or("0") == "1";
    s.ready = str("ready").value_or("0") == "1";
    s.waveform = str("waveform");
    s.arb = str("arb");
    s.arbFile = str("arb_file");
    s.frequencyHz = num("frequency_hz");
    s.sweepToHz = num("sweep_to_hz");
    s.sweepMode = str("sweep_mode");
    s.sweepDir = str("sweep_dir");
    s.amplitudeVpp = num("amplitude_vpp");
    s.offsetV = num("offset_v");
    s.phaseDeg = num("phase_deg");
    s.dutyPct = num("duty_pct");
    s.riseTimeS = num("rise_time_s");
    s.fallTimeS = num("fall_time_s");
    s.load = str("load");
    s.gain = str("gain");
    s.trigger = str("trigger");
    s.burstCount = whole("burst_count");
    s.burstRepetitions = whole("burst_repetitions");
    s.burstPeriodS = num("burst_period_s");
    s.initLevelV = num("init_level_v");
    s.lastLevelV = num("last_level_v");
    s.holdLast = flag("hold_last");
    s.debounceS = num("debounce_s");
    s.triggerOut = str("trigger_out");
    s.tempProtection = flag("temp_protection");
    s.axi = flag("axi");
    s.calibration = flag("calibration");
    s.setBy = str("set_by");
    if (const auto t = num("set_at")) {
        s.setAt = static_cast<int64_t>(*t);
    }
    return s;
}

}  // namespace rp::scope
