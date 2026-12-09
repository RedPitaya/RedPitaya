/**
 * @brief The fake of rp_hw (LEDs), hw-profiles (E3) and the E3 module probe.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "fake_hw.h"

#include <fstream>

#include "e3_module.h"
#include "rp_hw-profiles.h"

extern "C" {
#include "rp_hw.h"
}

namespace fakehw {

auto state() -> State& {
    static State s;
    return s;
}

auto reset() -> void {
    state() = State{};
}

auto loggedCalls() -> std::vector<std::string> {
    std::vector<std::string> calls;
    std::ifstream in(state().logFile);
    std::string line;
    while (std::getline(in, line)) {
        calls.push_back(line);
    }
    return calls;
}

}  // namespace fakehw

namespace {

auto fails(const char* name) -> bool {
    return fakehw::state().failing.count(name) > 0;
}

auto record(const std::string& call) -> void {
    auto& s = fakehw::state();
    s.calls.push_back(call);
    if (!s.logFile.empty()) {
        std::ofstream(s.logFile, std::ios::app) << call << "\n";
    }
}

auto get(const char* name, bool value, bool* out) -> int {
    if (fails(name)) {
        return RP_HW_EUF;
    }
    *out = value;
    return RP_HW_OK;
}

auto set(const char* name, bool value, bool& target) -> int {
    record(std::string(name) + "(" + (value ? "1" : "0") + ")");
    if (fails(name)) {
        return RP_HW_EUF;
    }
    target = value;
    return RP_HW_OK;
}

}  // namespace

int rp_GetLEDMMCState(bool* out) {
    return get("rp_GetLEDMMCState", fakehw::state().mmc, out);
}
int rp_SetLEDMMCState(bool enable) {
    return set("rp_SetLEDMMCState", enable, fakehw::state().mmc);
}
int rp_GetLEDHeartBeatState(bool* out) {
    return get("rp_GetLEDHeartBeatState", fakehw::state().hb, out);
}
int rp_SetLEDHeartBeatState(bool enable) {
    return set("rp_SetLEDHeartBeatState", enable, fakehw::state().hb);
}
int rp_GetLEDEthState(bool* out) {
    return get("rp_GetLEDEthState", fakehw::state().eth, out);
}
int rp_SetLEDEthState(bool enable) {
    return set("rp_SetLEDEthState", enable, fakehw::state().eth);
}

bool rp_HPGetIsE3PresentOrDefault() {
    return fakehw::state().e3Present;
}

bool checkExtensionModuleConnection(bool) {
    return fakehw::state().e3Module;
}
