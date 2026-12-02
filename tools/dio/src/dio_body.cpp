/**
 * @brief The actions of dio: get, set, dir, reset, pulse, wait, watch, ain, aout.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "dio_body.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

#include "rp-cli/fpga.h"
#include "rp-cli/locks.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/wait.h"
#include "rp.h"

namespace diotool {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::KeyValue;
using rp::cli::Values;
using Clock = std::chrono::steady_clock;

namespace {

constexpr const char* kImage = "v0.94";
constexpr size_t kMaxChanges = 10000;

auto detail(const char* key, const std::string& value) -> Json {
    Json d = Json::object();
    d[key] = value;
    return d;
}

// The lock of the subsystem is held until the end of the cleanup of run(); taken before librp,
// released after it.
auto holdLock(const char* subsystem, rp::cli::Output& out) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take(subsystem, "dio"));
    out.onCleanup(std::string("release the ") + subsystem + " lock", [lock]() mutable { lock.reset(); });
}

// librp maps the registers; released as the last cleanup action, after the ones that still use them
auto initApi(rp::cli::Output& out) -> void {
    RP_CLI_TRY(rp_InitReset(false));
    out.onCleanup("release librp", [] { rp_Release(); });
}

auto pinOf(const std::string& name) -> rp_dpin_t {
    const auto p = dpinOf(name);
    if (!p) {
        fail(Exit::Internal, "not a digital pin: " + name);
    }
    return static_cast<rp_dpin_t>(*p);
}

auto levelOf(const std::string& pin, const std::string& value) -> bool {
    if (value == "1" || value == "high") {
        return true;
    }
    if (value == "0" || value == "low") {
        return false;
    }
    fail(Exit::Param, pin + "=" + value + ": the level is 0 or 1", detail("value", value), "Give " + pin + "=0 or " + pin + "=1.");
}

auto readLevel(rp_dpin_t p) -> bool {
    rp_pinState_t st = RP_LOW;
    RP_CLI_TRY(rp_DpinGetState(p, &st));
    return st == RP_HIGH;
}

auto readOut(const std::string& name) -> bool {
    if (isLed(name)) {
        return true;
    }
    rp_pinDirection_t dir = RP_IN;
    RP_CLI_TRY(rp_DpinGetDirection(pinOf(name), &dir));
    return dir == RP_OUT;
}

auto writePins(rp::cli::Output& out, const PinFields& f, const std::vector<std::string>& names) -> void {
    for (size_t i = 0; i < names.size(); ++i) {
        out.set(f.name, {i}, names[i]);
        out.set(f.direction, {i}, readOut(names[i]) ? "out" : "in");
        out.set(f.level, {i}, readLevel(pinOf(names[i])) ? 1u : 0u);
    }
    if (!out.isJson()) {
        std::FILE* t = out.text();
        for (const auto& n : names) {
            std::fprintf(t, "%-7s %-3s %d\n", n.c_str(), readOut(n) ? "out" : "in", readLevel(pinOf(n)) ? 1 : 0);
        }
    }
}

auto names(const Values& v, const char* arg, const std::vector<std::string>& all) -> std::vector<std::string> {
    if (!v.isExplicit(arg)) {
        return all;
    }
    std::vector<std::string> n;
    for (const auto& s : v.getAll<std::string>(arg)) {
        n.push_back(s);
    }
    return n;
}

auto keyValues(const Values& v, const char* arg, const char* what) -> std::vector<KeyValue> {
    if (!v.isExplicit(arg)) {
        fail(Exit::Param, std::string("Give at least one ") + what, Json::object(), std::string("For example: dio --") + v.action() + " " + what);
    }
    return v.getAll<KeyValue>(arg);
}

auto sleepUntil(Clock::time_point t) -> void {
    // short sleeps so that a signal stops a long pulse or wait soon
    while (Clock::now() < t) {
        rp::cli::checkInterrupted();
        const auto left = t - Clock::now();
        std::this_thread::sleep_for(std::min<Clock::duration>(left, std::chrono::milliseconds(50)));
    }
}

auto seconds(Clock::duration d) -> double {
    return std::chrono::duration<double>(d).count();
}

}  // namespace

auto run(const Dio& d, const board::Context& ctx, const Values& v, rp::cli::Output& out) -> int {
    const std::string action = v.action().empty() ? "get" : v.action();
    const bool analog = action == "ain" || action == "aout";
    board::requireFpga(kImage, "dio", &out);
    holdLock(analog ? "slow_analog" : "dio", out);
    initApi(out);

    if (action == "get") {
        writePins(out, d.get, names(v, "pin", digitalPins(ctx)));
        return 0;
    }
    if (action == "set") {
        std::vector<std::string> done;
        for (const auto& kv : keyValues(v, "pin", "PIN=0|1")) {
            const bool level = levelOf(kv.key, kv.value);
            const auto p = pinOf(kv.key);
            if (!isLed(kv.key) && !readOut(kv.key)) {
                Json dd = Json::object();
                dd["pin"] = kv.key;
                out.warn(kv.key + " was an input: it is an output now", dd);
                RP_CLI_TRY(rp_DpinSetDirection(p, RP_OUT));
            }
            RP_CLI_TRY(rp_DpinSetState(p, level ? RP_HIGH : RP_LOW));
            done.push_back(kv.key);
        }
        writePins(out, d.set, done);
        return 0;
    }
    if (action == "dir") {
        std::vector<std::string> done;
        for (const auto& kv : keyValues(v, "pin", "PIN=in|out")) {
            if (kv.value != "in" && kv.value != "out") {
                fail(Exit::Param, kv.key + "=" + kv.value + ": the direction is in or out", detail("value", kv.value));
            }
            if (isLed(kv.key)) {
                if (kv.value == "in") {
                    fail(Exit::Param, kv.key + " is a LED: always an output", detail("pin", kv.key));
                }
            } else {
                RP_CLI_TRY(rp_DpinSetDirection(pinOf(kv.key), kv.value == "out" ? RP_OUT : RP_IN));
            }
            done.push_back(kv.key);
        }
        writePins(out, d.dir, done);
        return 0;
    }
    if (action == "reset") {
        RP_CLI_TRY(rp_DpinReset());
        writePins(out, d.reset, digitalPins(ctx));
        return 0;
    }
    if (action == "pulse") {
        const std::string pin = v.get<std::string>("pin");
        const auto p = pinOf(pin);
        const bool high = v.get<std::string>("active") == "high";
        const auto width = std::chrono::duration_cast<Clock::duration>(v.get<rp::cli::Duration>("width").value);
        const auto period = v.isExplicit("period") ? std::chrono::duration_cast<Clock::duration>(v.get<rp::cli::Duration>("period").value) : 2 * width;
        const uint64_t count = v.get<uint64_t>("count");
        if (period <= width) {
            Json dd = Json::object();
            dd["option"] = "period";
            fail(Exit::Range, "--period must be longer than --width", dd, "Give a longer --period, or leave it out (twice --width).");
        }
        const rp_pinState_t active = high ? RP_HIGH : RP_LOW;
        const rp_pinState_t idle = high ? RP_LOW : RP_HIGH;
        if (!isLed(pin)) {
            RP_CLI_TRY(rp_DpinSetDirection(p, RP_OUT));
        }
        RP_CLI_TRY(rp_DpinSetState(p, idle));
        out.onCleanup("back to the idle level", [p, idle] { rp_DpinSetState(p, idle); });
        const auto t0 = Clock::now();
        auto last = t0;
        for (uint64_t i = 0; i < count; ++i) {
            const auto start = t0 + period * static_cast<long>(i);
            sleepUntil(start);
            RP_CLI_TRY(rp_DpinSetState(p, active));
            sleepUntil(start + width);
            RP_CLI_TRY(rp_DpinSetState(p, idle));
            last = Clock::now();
        }
        out.set(d.pulsePin, pin);
        out.set(d.pulseActive, high ? "high" : "low");
        out.set(d.pulseCount, count);
        out.set(d.pulseWidthS, seconds(width));
        out.set(d.pulsePeriodS, seconds(period));
        out.set(d.pulseTookS, seconds(last - t0));
        if (!out.isJson()) {
            std::fprintf(out.text(), "%s: %llu pulse(s) of %g s, %s, in %.6f s\n", pin.c_str(), static_cast<unsigned long long>(count), seconds(width),
                         high ? "high" : "low", seconds(last - t0));
        }
        return 0;
    }
    if (action == "wait") {
        const auto kv = v.get<KeyValue>("pin");
        const bool want = levelOf(kv.key, kv.value);
        const auto p = pinOf(kv.key);
        const auto deadline = rp::cli::Deadline::after(v.get<rp::cli::Duration>("timeout"));
        const auto t0 = Clock::now();
        rp::cli::waitUntil([&] { return readLevel(p) == want; }, deadline, kv.key + " at " + (want ? "1" : "0"));
        const double waited = seconds(Clock::now() - t0);
        out.set(d.waitPin, kv.key);
        out.set(d.waitLevel, want ? 1u : 0u);
        out.set(d.waitWaitedS, waited);
        if (!out.isJson()) {
            std::fprintf(out.text(), "%s is %d after %.6f s\n", kv.key.c_str(), want ? 1 : 0, waited);
        }
        return 0;
    }
    if (action == "watch") {
        std::vector<std::string> dios;
        for (const auto& n : digitalPins(ctx)) {
            if (!isLed(n)) {
                dios.push_back(n);
            }
        }
        const auto watched = names(v, "pin", dios);
        std::vector<rp_dpin_t> ps;
        std::vector<bool> level;
        for (const auto& n : watched) {
            ps.push_back(pinOf(n));
            level.push_back(readLevel(ps.back()));
        }
        for (size_t i = 0; i < watched.size(); ++i) {
            out.set(d.watchStartName, {i}, watched[i]);
            out.set(d.watchStartLevel, {i}, level[i] ? 1u : 0u);
        }
        if (out.isJson()) {
            out.result()["changes"] = Json::array();
        }
        const auto duration = std::chrono::duration_cast<Clock::duration>(v.get<rp::cli::Duration>("duration").value);
        const auto t0 = Clock::now();
        auto next = t0;
        uint64_t polls = 0;
        size_t changes = 0;
        bool truncated = false;
        while (Clock::now() - t0 < duration) {
            rp::cli::checkInterrupted();
            next += std::chrono::milliseconds(1);
            std::this_thread::sleep_until(next);
            ++polls;
            const double t = seconds(Clock::now() - t0);
            for (size_t i = 0; i < ps.size(); ++i) {
                const bool l = readLevel(ps[i]);
                if (l == level[i]) {
                    continue;
                }
                level[i] = l;
                if (changes >= kMaxChanges) {
                    truncated = true;
                    continue;
                }
                out.set(d.watchChangeTimeS, {changes}, t);
                out.set(d.watchChangeName, {changes}, watched[i]);
                out.set(d.watchChangeLevel, {changes}, l ? 1u : 0u);
                if (!out.isJson()) {
                    std::fprintf(out.text(), "%10.6f  %-7s %d\n", t, watched[i].c_str(), l ? 1 : 0);
                }
                ++changes;
            }
        }
        out.set(d.watchDurationS, seconds(Clock::now() - t0));
        out.set(d.watchPolls, polls);
        out.set(d.watchTruncated, truncated);
        if (truncated) {
            out.warn("More than 10000 changes: the rest is left out");
        }
        return 0;
    }
    if (action == "ain") {
        size_t i = 0;
        for (const auto& n : names(v, "input", analogInputs(ctx))) {
            const unsigned pin = static_cast<unsigned>(n.back() - '0');
            float value = 0;
            uint32_t raw = 0;
            RP_CLI_TRY(rp_AIpinGetValue(pin, &value, &raw));
            out.set(d.ainName, {i}, n);
            out.set(d.ainValueV, {i}, rp::cli::floatToDouble(value));
            out.set(d.ainRaw, {i}, raw);
            if (!out.isJson()) {
                std::fprintf(out.text(), "%-5s %8.4f V  (%u)\n", n.c_str(), value, raw);
            }
            ++i;
        }
        return 0;
    }
    // aout: set the given outputs, then show them (every output without arguments)
    std::vector<std::string> shown;
    if (v.isExplicit("output")) {
        for (const auto& kv : v.getAll<KeyValue>("output")) {
            const unsigned pin = static_cast<unsigned>(kv.key.back() - '0');
            char* end = nullptr;
            const double volts = std::strtod(kv.value.c_str(), &end);
            if (kv.value.empty() || end == nullptr || *end != '\0') {
                fail(Exit::Param, kv.key + "=" + kv.value + ": a voltage, as 1.2", detail("value", kv.value));
            }
            float lo = 0, hi = 0;
            RP_CLI_TRY(rp_AOpinGetRange(pin, &lo, &hi));
            if (volts < lo || volts > hi) {
                Json dd = Json::object();
                dd["output"] = kv.key;
                dd["value"] = volts;
                Json range = Json::object();
                range["min"] = rp::cli::floatToDouble(lo);
                range["max"] = rp::cli::floatToDouble(hi);
                dd["range"] = range;
                char m[128];
                std::snprintf(m, sizeof(m), "%s=%g V is out of the range of the output [%g .. %g] V", kv.key.c_str(), volts, lo, hi);
                fail(Exit::Range, m, dd, "Give a voltage within the range.");
            }
            RP_CLI_TRY(rp_AOpinSetValue(pin, static_cast<float>(volts)));
            shown.push_back(kv.key);
        }
    } else {
        shown = analogOutputs(ctx);
    }
    for (size_t i = 0; i < shown.size(); ++i) {
        const unsigned pin = static_cast<unsigned>(shown[i].back() - '0');
        float value = 0, lo = 0, hi = 0;
        uint32_t raw = 0;
        RP_CLI_TRY(rp_AOpinGetValue(pin, &value, &raw));
        RP_CLI_TRY(rp_AOpinGetRange(pin, &lo, &hi));
        out.set(d.aoutName, {i}, shown[i]);
        out.set(d.aoutValueV, {i}, rp::cli::floatToDouble(value));
        out.set(d.aoutRaw, {i}, raw);
        out.set(d.aoutMinV, {i}, rp::cli::floatToDouble(lo));
        out.set(d.aoutMaxV, {i}, rp::cli::floatToDouble(hi));
        if (!out.isJson()) {
            std::fprintf(out.text(), "%-5s %8.4f V  (%u)  [%g .. %g]\n", shown[i].c_str(), value, raw, lo, hi);
        }
    }
    return 0;
}

}  // namespace diotool
