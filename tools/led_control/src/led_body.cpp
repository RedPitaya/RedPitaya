/**
 * @brief The named form of led_control: read the LEDs, turn them on or off.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "led_body.h"

#include <cstdio>
#include <optional>
#include <vector>

#include "e3_module.h"
#include "rp-cli/error.h"
#include "rp-cli/lease.h"
#include "rp-cli/locks.h"

extern "C" {
#include "rp_hw.h"
}

namespace ledtool {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::KeyValue;
using rp::cli::Values;

namespace {

constexpr const char* kTool = "led_control";

struct Led {
    const char* name;
    int (*get)(bool*);
    int (*set)(bool);
    const char* getCall;  // for the details of an error
    const char* setCall;
};

auto leds() -> const std::vector<Led>& {
    static const std::vector<Led> all = {
        {"MMC", rp_GetLEDMMCState, rp_SetLEDMMCState, "rp_GetLEDMMCState", "rp_SetLEDMMCState"},
        {"HB", rp_GetLEDHeartBeatState, rp_SetLEDHeartBeatState, "rp_GetLEDHeartBeatState", "rp_SetLEDHeartBeatState"},
        {"ETH", rp_GetLEDEthState, rp_SetLEDEthState, "rp_GetLEDEthState", "rp_SetLEDEthState"},
    };
    return all;
}

auto ledOf(const std::string& name) -> const Led& {
    for (const auto& l : leds()) {
        if (name == l.name) {
            return l;
        }
    }
    fail(Exit::Internal, "not an LED: " + name);
}

[[noreturn]] auto hwError(const Led& led, bool setting, int code) -> void {
    const char* call = setting ? led.setCall : led.getCall;
    Json d = Json::object();
    d["led"] = led.name;
    d["call"] = call;
    d["hw_code"] = code;
    fail(Exit::Hw, std::string("Can not ") + (setting ? "set" : "read") + " the " + led.name + " LED (" + call + ": " + std::to_string(code) + ")", d,
         "MMC and HB are /sys/class/leds/led8 and led9, ETH a register of the Ethernet PHY (eth0): check that they exist and that the tool runs as root.");
}

auto readLed(const Led& led) -> bool {
    bool on = false;
    if (const int code = led.get(&on); code != RP_HW_OK) {
        hwError(led, false, code);
    }
    return on;
}

auto stateOf(const KeyValue& kv) -> bool {
    std::string v;
    for (const char c : kv.value) {
        v += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    if (v == "on" || v == "1") {
        return true;
    }
    if (v == "off" || v == "0") {
        return false;
    }
    Json d = Json::object();
    d["led"] = kv.key;
    d["value"] = kv.value;
    fail(Exit::Param, kv.key + "=" + kv.value + ": the state is on or off", d, "Give " + kv.key + "=on or " + kv.key + "=off.");
}

// The state of `names`, in the result and in the text output.
auto report(rp::cli::Output& out, const LedFields& f, const std::vector<std::string>& names) -> void {
    std::vector<bool> states;
    for (size_t i = 0; i < names.size(); ++i) {
        states.push_back(readLed(ledOf(names[i])));
        out.set(f.name, {i}, names[i]);
        out.set(f.enabled, {i}, static_cast<bool>(states.back()));
    }
    if (!out.isJson()) {
        for (size_t i = 0; i < names.size(); ++i) {
            std::fprintf(out.text(), "%-3s %s\n", names[i].c_str(), states[i] ? "on" : "off");
        }
    }
}

// Another owner's active lease stops a change (reading is not stopped, as for the other tools).
auto requireNoForeignLease(const std::string& root) -> void {
    if (const auto h = board::leaseHolder(board::callerLeaseToken(), root)) {
        rp::cli::Error e{Exit::Busy, h->message, h->remedy, h->details};
        throw rp::cli::CliError(std::move(e));
    }
}

// Turning HB off with the E3 extension module connected reboots the board: refused without --force.
auto guardHeartbeat(const board::Context& ctx, const Values& v, rp::cli::Output& out) -> void {
    // a model that can not be read: probe the module anyway
    const bool e3 = !ctx.available() || ctx.facts().e3;
    if (!e3 || !checkExtensionModuleConnection(true)) {
        return;
    }
    Json d = Json::object();
    d["led"] = "HB";
    d["e3_module"] = true;
    if (!v.has("force")) {
        d["option"] = "--force";
        fail(Exit::Param, "The E3 extension module resets the board when the heartbeat stops: HB stays on", d,
             "Keep HB on; --force turns it off anyway and the board reboots.");
    }
    out.warn("Turning HB off with the E3 extension module connected: the board reboots", d);
}

auto doSet(const LedControl& l, const board::Context& ctx, const Values& v, rp::cli::Output& out, const std::string& root) -> void {
    if (!v.isExplicit("led")) {
        fail(Exit::Param, "Give at least one LED=on|off", Json::object(), "For example: led_control --set ETH=off");
    }
    std::vector<std::string> names;
    std::vector<bool> states;
    bool hbOff = false;
    for (const auto& kv : v.getAll<KeyValue>("led")) {
        for (const auto& n : names) {
            if (n == kv.key) {
                Json d = Json::object();
                d["led"] = kv.key;
                fail(Exit::Param, kv.key + " is given more than once", d, "Give each LED once.");
            }
        }
        names.push_back(kv.key);
        states.push_back(stateOf(kv));
        hbOff = hbOff || (kv.key == "HB" && !states.back());
    }
    if (v.has("force") && !hbOff) {
        out.warn("--force is only for HB=off: nothing to force");
    }
    if (hbOff) {
        guardHeartbeat(ctx, v, out);
    }
    requireNoForeignLease(root);
    // the LEDs belong to the DIO block, as in dio; held only while they are set
    const auto lock = board::SubsystemLock::take("dio", kTool, root);
    for (size_t i = 0; i < names.size(); ++i) {
        const Led& led = ledOf(names[i]);
        if (const int code = led.set(states[i]); code != RP_HW_OK) {
            hwError(led, true, code);
        }
    }
    report(out, l.set, names);
}

}  // namespace

auto run(const LedControl& l, const board::Context& ctx, const Values& v, rp::cli::Output& out, const std::string& root) -> int {
    if (v.action() == "set") {
        doSet(l, ctx, v, out, root);
        return 0;
    }
    std::vector<std::string> names;
    if (v.isExplicit("led")) {
        for (const auto& n : v.getAll<std::string>("led")) {
            names.push_back(n);
        }
    } else {
        names = ledNames();
    }
    report(out, l.get, names);
    return 0;
}

}  // namespace ledtool
