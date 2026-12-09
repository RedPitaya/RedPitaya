/**
 * @brief A fake of the librp calls of daisy_tool.
 */

#include "fake_rp.h"

#include <cmath>
#include <cstdio>
#include <fstream>

#include "rp.h"

namespace fakerp {

auto state() -> State& {
    static State s;
    return s;
}

auto reset() -> void {
    const std::string log = state().logFile;
    state() = State{};
    state().logFile = log;
}

auto loggedCalls() -> std::vector<std::string> {
    std::vector<std::string> calls;
    std::ifstream in(state().logFile);
    for (std::string line; std::getline(in, line);) {
        calls.push_back(line);
    }
    return calls;
}

namespace {

auto fails(const char* call) -> bool {
    return state().failing.count(call) != 0;
}

auto log(const std::string& call) -> void {
    state().calls.push_back(call);
    if (!state().logFile.empty()) {
        std::ofstream(state().logFile, std::ios::app) << call << "\n";
    }
}

auto num(double v) -> std::string {
    char b[64];
    std::snprintf(b, sizeof b, "%g", v);
    return b;
}

}  // namespace

}  // namespace fakerp

using fakerp::state;

int rp_InitReset(bool) {
    if (fakerp::fails("rp_InitReset")) {
        return RP_EMMD;
    }
    state().inited = true;
    return RP_OK;
}

int rp_Release() {
    state().inited = false;
    return RP_OK;
}

int rp_EnableDebugReg() {
    fakerp::log("rp_EnableDebugReg()");
    return RP_OK;
}

int rp_SetEnableDaisyChainTrigSync(bool enable) {
    fakerp::log("rp_SetEnableDaisyChainTrigSync(" + std::to_string(enable) + ")");
    if (fakerp::fails("rp_SetEnableDaisyChainTrigSync")) {
        return RP_EMMD;
    }
    state().trigSync = enable;
    return RP_OK;
}

int rp_GetEnableDaisyChainTrigSync(bool* status) {
    if (fakerp::fails("rp_GetEnableDaisyChainTrigSync")) {
        return RP_EMMD;
    }
    *status = state().trigSync;
    return RP_OK;
}

int rp_SetEnableDaisyChainClockSync(bool enable) {
    fakerp::log("rp_SetEnableDaisyChainClockSync(" + std::to_string(enable) + ")");
    if (!state().clockSupported) {
        return RP_NOTS;
    }
    state().clockTx = enable;
    state().clockRx = enable;
    return RP_OK;
}

int rp_GetEnableDaisyChainClockSync(bool* s) {
    if (!state().clockSupported) {
        return RP_NOTS;
    }
    *s = state().clockTx && state().clockRx;
    return RP_OK;
}

int rp_SetDpinEnableTrigOutput(bool enable) {
    fakerp::log("rp_SetDpinEnableTrigOutput(" + std::to_string(enable) + ")");
    state().trigOut = enable;
    return RP_OK;
}

int rp_GetDpinEnableTrigOutput(bool* s) {
    *s = state().trigOut;
    return RP_OK;
}

int rp_SetSourceTrigOutput(rp_outTiggerMode_t mode) {
    fakerp::log("rp_SetSourceTrigOutput(" + std::string(mode == OUT_TR_DAC ? "DAC" : "ADC") + ")");
    state().source = mode == OUT_TR_DAC ? 1 : 0;
    return RP_OK;
}

int rp_GetSourceTrigOutput(rp_outTiggerMode_t* mode) {
    *mode = state().source == 1 ? OUT_TR_DAC : OUT_TR_ADC;
    return RP_OK;
}

int rp_AcqSetExtTriggerDebouncerUs(double v) {
    fakerp::log("rp_AcqSetExtTriggerDebouncerUs(" + fakerp::num(v) + ")");
    if (fakerp::fails("rp_AcqSetExtTriggerDebouncerUs")) {
        return RP_EMMD;
    }
    state().adcUs = v;
    return RP_OK;
}

int rp_AcqGetExtTriggerDebouncerUs(double* v) {
    *v = state().adcUs;
    return RP_OK;
}

int rp_GenSetExtTriggerDebouncerUs(double v) {
    fakerp::log("rp_GenSetExtTriggerDebouncerUs(" + fakerp::num(v) + ")");
    state().dacUs = v;
    return RP_OK;
}

int rp_GenGetExtTriggerDebouncerUs(double* v) {
    *v = state().dacUs;
    return RP_OK;
}

int rp_GetDaisyChainTrigReg(uint32_t* value) {
    *value = (state().trigSync ? 1u : 0u) | (state().trigOut ? 2u : 0u) | (state().source == 1 ? 4u : 0u) | state().extReserved;
    return RP_OK;
}

int rp_GetDaisyChainClockSyncTxRx(bool* tx, bool* rx) {
    if (!state().clockSupported) {
        return RP_NOTS;
    }
    *tx = state().clockTx;
    *rx = state().clockRx;
    return RP_OK;
}

// the registers hold clocks of 125 MHz (the facts of the tests)
int rp_AcqGetExtTriggerDebouncerRaw(uint32_t* value) {
    *value = static_cast<uint32_t>(std::llround(state().adcUs * 125));
    return RP_OK;
}

int rp_GenGetExtTriggerDebouncerRaw(uint32_t* value) {
    *value = static_cast<uint32_t>(std::llround(state().dacUs * 125));
    return RP_OK;
}
