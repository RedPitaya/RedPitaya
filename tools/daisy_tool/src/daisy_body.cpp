/**
 * @brief The named form of daisy_tool: read the daisy chain settings, change them.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "daisy_body.h"

#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "rp-cli/fpga.h"
#include "rp-cli/locks.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/units.h"
#include "rp.h"

namespace daisytool {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;

namespace {

constexpr const char* kTool = "daisy_tool";
constexpr const char* kImage = "v0.94";

auto onOff(bool b) -> const char* {
    return b ? "on" : "off";
}

[[noreturn]] auto unsupported(const board::Context& ctx, const char* option, const char* what) -> void {
    Json d = Json::object();
    d["option"] = option;
    d["model"] = ctx.facts().modelName;
    fail(Exit::Unsupported, std::string("This board model has no ") + what, d, std::string("Leave out --") + option + ".");
}

auto hold(const char* subsystem, const std::string& root, rp::cli::Output& out) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take(subsystem, kTool, root));
    out.onCleanup(std::string("release the ") + subsystem + " lock", [lock]() mutable { lock.reset(); });
}

auto report(const Daisy& d, const board::Context& ctx, rp::cli::Output& out, const std::vector<std::string>& changed) -> void {
    const bool known = ctx.available();
    bool trig = false;
    RP_CLI_TRY(rp_GetEnableDaisyChainTrigSync(&trig));
    std::optional<bool> clock;
    if (!known || ctx.facts().daisyClock) {
        bool c = false;
        if (rp_GetEnableDaisyChainClockSync(&c) == RP_OK) {
            clock = c;
        }
    }
    bool outEn = false;
    RP_CLI_TRY(rp_GetDpinEnableTrigOutput(&outEn));
    rp_outTiggerMode_t mode = OUT_TR_ADC;
    Json source = nullptr;
    if (rp_GetSourceTrigOutput(&mode) == RP_OK) {
        source = mode == OUT_TR_DAC ? "dac" : "adc";
    }
    const std::string trigOut = !outEn ? "off" : (mode == OUT_TR_DAC ? "dac" : "adc");
    double adcUs = 0;
    RP_CLI_TRY(rp_AcqGetExtTriggerDebouncerUs(&adcUs));
    std::optional<double> dacS;
    if (!known || ctx.facts().dacPresent) {
        double dacUs = 0;
        RP_CLI_TRY(rp_GenGetExtTriggerDebouncerUs(&dacUs));
        dacS = dacUs * 1e-6;
    }

    out.set(d.trigSync, trig);
    out.set(d.clockSync, clock ? Json(*clock) : Json(nullptr));
    out.set(d.triggerOut, trigOut);
    out.set(d.triggerOutSource, source);
    out.set(d.adcDebounceS, adcUs * 1e-6);
    out.set(d.dacDebounceS, dacS ? Json(*dacS) : Json(nullptr));
    // the raw register values as librp reads them from the FPGA
    uint32_t extReg = 0;
    RP_CLI_TRY(rp_GetDaisyChainTrigReg(&extReg));
    uint32_t adcReg = 0;
    RP_CLI_TRY(rp_AcqGetExtTriggerDebouncerRaw(&adcReg));
    Json dacReg = nullptr;
    if (dacS) {
        uint32_t r = 0;
        RP_CLI_TRY(rp_GenGetExtTriggerDebouncerRaw(&r));
        dacReg = static_cast<uint64_t>(r);
    }
    Json tx = nullptr;
    Json rx = nullptr;
    if (clock) {
        bool t = false;
        bool r = false;
        if (rp_GetDaisyChainClockSyncTxRx(&t, &r) == RP_OK) {
            tx = t;
            rx = r;
        }
    }
    out.set(d.regExtTrigger, static_cast<uint64_t>(extReg));
    out.set(d.regAdcDebounce, static_cast<uint64_t>(adcReg));
    out.set(d.regDacDebounce, dacReg);
    out.set(d.regClockTx, tx);
    out.set(d.regClockRx, rx);
    out.result()["changed"] = Json::array();  // also when nothing was set
    for (size_t i = 0; i < changed.size(); ++i) {
        out.set(d.changed, {i}, changed[i]);
    }
    if (!out.isJson()) {
        std::FILE* t = out.text();
        std::fprintf(t, "trig_sync     %s\n", onOff(trig));
        std::fprintf(t, "clock_sync    %s\n", clock ? onOff(*clock) : "-");
        std::fprintf(t, "trigger_out   %s\n", trigOut.c_str());
        std::fprintf(t, "adc_debounce  %s\n", rp::cli::formatDuration(adcUs * 1e-6).c_str());
        std::fprintf(t, "dac_debounce  %s\n", dacS ? rp::cli::formatDuration(*dacS).c_str() : "-");
    }
}

}  // namespace

auto run(const Daisy& d, const board::Context& ctx, const Values& v, rp::cli::Output& out, const std::string& root) -> int {
    const bool known = ctx.available();
    const bool trig = v.isExplicit("trig_sync");
    const bool clock = v.isExplicit("clock_sync");
    const bool tout = v.isExplicit("trigger_out");
    const bool adc = v.isExplicit("adc_debounce");
    const bool dac = v.isExplicit("dac_debounce");

    // what the model does not have: before the image and the locks
    if (clock && known && !ctx.facts().daisyClock) {
        unsupported(ctx, "clock_sync", "clock sync over the daisy chain");
    }
    if (dac && known && !ctx.facts().dacPresent) {
        unsupported(ctx, "dac_debounce", "DAC (no generator trigger)");
    }
    if (tout && known && !ctx.facts().dacPresent && v.get<std::string>("trigger_out") == "dac") {
        unsupported(ctx, "trigger_out", "DAC (no generator trigger)");
    }

    board::requireFpga(kImage, kTool, &out, root);
    if (trig || clock || tout || adc) {
        hold("fast_adc", root, out);
    }
    if (trig || clock || tout || dac) {
        hold("fast_dac", root, out);
    }
    RP_CLI_TRY(rp_InitReset(false));
    out.onCleanup("release librp", [] { rp_Release(); });

    std::vector<std::string> changed;
    if (clock) {
        RP_CLI_TRY(rp_SetEnableDaisyChainClockSync(v.get<std::string>("clock_sync") == "on"));
        changed.push_back("clock_sync");
    }
    if (trig) {
        RP_CLI_TRY(rp_SetEnableDaisyChainTrigSync(v.get<std::string>("trig_sync") == "on"));
        changed.push_back("trig_sync");
    }
    if (tout) {
        const std::string m = v.get<std::string>("trigger_out");
        if (m == "off") {
            RP_CLI_TRY(rp_SetDpinEnableTrigOutput(false));
        } else {
            RP_CLI_TRY(rp_SetSourceTrigOutput(m == "dac" ? OUT_TR_DAC : OUT_TR_ADC));
            RP_CLI_TRY(rp_SetDpinEnableTrigOutput(true));
        }
        changed.push_back("trigger_out");
    }
    if (adc) {
        RP_CLI_TRY(rp_AcqSetExtTriggerDebouncerUs(v.get<rp::cli::Duration>("adc_debounce").seconds() * 1e6));
        changed.push_back("adc_debounce");
    }
    if (dac) {
        RP_CLI_TRY(rp_GenSetExtTriggerDebouncerUs(v.get<rp::cli::Duration>("dac_debounce").seconds() * 1e6));
        changed.push_back("dac_debounce");
    }
    report(d, ctx, out, changed);
    return 0;
}

}  // namespace daisytool
