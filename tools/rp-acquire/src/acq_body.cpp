/**
 * @brief The actions of rp-acquire: one capture, a series of captures, the status.
 *
 * A capture goes in steps: the plan (every option checked before the board is touched), the
 * set-up (the FPGA owner, the lock, librp, the calibration, the inputs, the trigger), one shot
 * (arm, wait, stop, read) as often as a series needs, then the result and the file.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "acq_body.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "axi_mem.h"
#include "hw.h"
#include "rp-cli/fpga.h"
#include "rp-cli/locks.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/wait.h"
#include "rp.h"

namespace acqtool {

namespace board = rp::cli::board;
namespace files = rp::cli::files;
namespace stats = rp::cli::stats;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;

namespace {

constexpr const char* kImage = "v0.94";

auto detail(const char* option, Json value = Json()) -> Json {
    Json d = Json::object();
    d["option"] = option;
    if (!value.isNull()) {
        d["value"] = value;
    }
    return d;
}

auto rpChannel(int ch) -> rp_channel_t {
    return static_cast<rp_channel_t>(ch - 1);
}

struct Trigger {
    rp_acq_trig_src_t source = RP_TRIG_SRC_NOW;
    int channel = 0;  // 1..4 of an input, 0 now, -1 external, -2 the generator
    auto hasLevel() const -> bool { return channel != 0 && channel != -2; }
};

auto triggerOf(const std::string& t) -> Trigger {
    if (t == "now") {
        return {RP_TRIG_SRC_NOW, 0};
    }
    const std::string edge = t.substr(t.size() - 2);
    const int e = edge == "pe" ? 0 : edge == "ne" ? 1 : 2;
    if (t.rfind("ext_", 0) == 0) {
        static const rp_acq_trig_src_t ext[3] = {RP_TRIG_SRC_EXT_PE, RP_TRIG_SRC_EXT_NE, RP_TRIG_SRC_EXT_AE};
        return {ext[e], -1};
    }
    if (t.rfind("awg_", 0) == 0) {
        static const rp_acq_trig_src_t awg[3] = {RP_TRIG_SRC_AWG_PE, RP_TRIG_SRC_AWG_NE, RP_TRIG_SRC_AWG_AE};
        return {awg[e], -2};
    }
    const int ch = t[2] - '0';
    static const rp_acq_trig_src_t table[4][3] = {{RP_TRIG_SRC_CHA_PE, RP_TRIG_SRC_CHA_NE, RP_TRIG_SRC_CHA_AE},
                                                  {RP_TRIG_SRC_CHB_PE, RP_TRIG_SRC_CHB_NE, RP_TRIG_SRC_CHB_AE},
                                                  {RP_TRIG_SRC_CHC_PE, RP_TRIG_SRC_CHC_NE, RP_TRIG_SRC_CHC_AE},
                                                  {RP_TRIG_SRC_CHD_PE, RP_TRIG_SRC_CHD_NE, RP_TRIG_SRC_CHD_AE}};
    return {table[ch - 1][e], ch};
}

auto triggerName(rp_acq_trig_src_t s) -> std::string {
    switch (s) {
        case RP_TRIG_SRC_DISABLED:
            return "disabled";
        case RP_TRIG_SRC_NOW:
            return "now";
        case RP_TRIG_SRC_CHA_PE:
            return "ch1_pe";
        case RP_TRIG_SRC_CHA_NE:
            return "ch1_ne";
        case RP_TRIG_SRC_CHA_AE:
            return "ch1_ae";
        case RP_TRIG_SRC_CHB_PE:
            return "ch2_pe";
        case RP_TRIG_SRC_CHB_NE:
            return "ch2_ne";
        case RP_TRIG_SRC_CHB_AE:
            return "ch2_ae";
        case RP_TRIG_SRC_CHC_PE:
            return "ch3_pe";
        case RP_TRIG_SRC_CHC_NE:
            return "ch3_ne";
        case RP_TRIG_SRC_CHC_AE:
            return "ch3_ae";
        case RP_TRIG_SRC_CHD_PE:
            return "ch4_pe";
        case RP_TRIG_SRC_CHD_NE:
            return "ch4_ne";
        case RP_TRIG_SRC_CHD_AE:
            return "ch4_ae";
        case RP_TRIG_SRC_EXT_PE:
            return "ext_pe";
        case RP_TRIG_SRC_EXT_NE:
            return "ext_ne";
        case RP_TRIG_SRC_EXT_AE:
            return "ext_ae";
        case RP_TRIG_SRC_AWG_PE:
            return "awg_pe";
        case RP_TRIG_SRC_AWG_NE:
            return "awg_ne";
        case RP_TRIG_SRC_AWG_AE:
            return "awg_ae";
        default:
            return "unknown (" + std::to_string(static_cast<int>(s)) + ")";
    }
}

// The lock of the subsystem is held until the end of the cleanup of run(): another tool must not
// start on the hardware while this one still puts it back (stops the acquisition). Taken before
// librp is initialized, so it is released after librp.
auto holdLock(const char* subsystem, const char* tool, rp::cli::Output& out, const std::string& root) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take(subsystem, tool, root));
    out.onCleanup(std::string("release the ") + subsystem + " lock", [lock]() mutable { lock.reset(); });
}

// librp maps the FPGA registers; no reset of the board: the generator keeps running. It is released
// as the last cleanup action of run(), after the others (stop the acquisition) that still need the
// registers: a release in a destructor would come first, when the body ends, and leave them
// without effect.
auto initApi(rp::scope::Hw& api, bool debug, rp::cli::Output& out) -> void {
    RP_CLI_TRY(api.init(debug));
    out.onCleanup("release librp", [&api] { api.release(); });
}

struct Channel {
    int ch = 1;
    // split trigger: its own source, level, wait, trigger point and time
    std::string trigName;
    Trigger trig;
    double level = 0;
    double waited = 0;
    uint32_t pos = 0;
    std::optional<uint64_t> triggerNs;
    bool hv = false;
    std::optional<bool> dc;  // null: no AC/DC on the model
    double scale = 0, offset = 0;
    std::vector<int16_t> counts;
};

// Everything the options say, checked before the board is touched.
struct Plan {
    uint64_t n = 0;
    uint64_t dec = 1;
    uint64_t pre = 0;
    uint32_t bufferSamples = 0;  // --axi: n rounded up to 8 (librp takes multiples of 8)
    bool axi = false, bits16 = false, calibration = true, split = false, averaging = true, interrupts = false;
    std::string trigName;
    Trigger trig;
    double level = 0;
    std::vector<Channel> chans;
    std::vector<bool> hv, dc;
    int bits = 14;
    double rate = 0;
    rp::cli::Duration timeout;
};

auto selectedChannels(const board::Context& ctx, const Values& v) -> std::vector<int> {
    std::vector<int> all;
    for (const auto& c : board::adcChannels(ctx)) {
        all.push_back(std::stoi(c));
    }
    if (!v.isExplicit("channel")) {
        return all;
    }
    std::vector<int> picked;
    for (const auto& c : v.getAll<std::string>("channel")) {
        if (c == "all") {
            return all;
        }
        const int n = std::stoi(c);
        if (std::find(picked.begin(), picked.end(), n) == picked.end()) {
            picked.push_back(n);
        }
    }
    std::sort(picked.begin(), picked.end());
    return picked;
}

auto optionString(const Values& v, const std::string& name) -> std::optional<std::string> {
    if (v.isExplicit(name)) {
        return v.get<std::string>(name);
    }
    return std::nullopt;
}

auto makePlan(const board::Context& ctx, const Values& v, bool series) -> Plan {
    const board::BoardFacts& facts = ctx.facts();
    Plan p;
    p.n = v.get<uint64_t>("samples");
    p.dec = v.get<uint64_t>("decimation");
    p.axi = v.has("axi");
    p.bits16 = v.has("bits16");
    p.calibration = v.get<bool>("calibration");
    p.averaging = v.get<std::string>("averaging") == "on";
    p.interrupts = v.has("int");
    p.trigName = v.get<std::string>("trigger");
    p.trig = triggerOf(p.trigName);
    p.level = v.get<double>("level");
    p.timeout = v.get<rp::cli::Duration>("timeout");
    board::requireDecimation(p.dec);
    p.rate = static_cast<double>(facts.adcRateHz) / static_cast<double>(p.dec);
    p.pre = v.get<uint64_t>("pre_trigger");
    if (v.has("pre_trigger_time")) {
        p.pre = static_cast<uint64_t>(std::llround(v.get<rp::cli::Duration>("pre_trigger_time").seconds() * p.rate));
    }
    if (!p.axi && p.n > board::kAdcBufferSamples) {
        fail(Exit::Range, "--samples " + std::to_string(p.n) + " is more than the 16384 of the acquisition buffer", detail("samples", p.n),
             "Use --axi for longer captures, or fewer samples.");
    }
    if (p.pre >= p.n) {
        fail(Exit::Range, "--pre-trigger " + std::to_string(p.pre) + " samples are not less than --samples " + std::to_string(p.n), detail("pre_trigger", p.pre),
             "The samples before the trigger are part of the capture: give fewer than --samples.");
    }
    p.bufferSamples = static_cast<uint32_t>((p.n + 7) / 8 * 8);
    if (!series && (v.isExplicit("count") || v.isExplicit("interval"))) {
        fail(Exit::Param, "--count and --interval go with --series", detail(v.isExplicit("count") ? "count" : "interval"), "rp-acquire --series --count N ...");
    }
    // split trigger: --triggerN of every input that has one
    for (int i = 1; i <= facts.adcChannels; ++i) {
        p.split = p.split || v.isExplicit("trigger" + std::to_string(i));
    }
    if (p.split && p.axi) {
        fail(Exit::Param, "--axi does not work with split triggers (--triggerN)", detail("axi"), "Use --trigger with --axi, or leave --axi out.");
    }
    if (p.split && series) {
        fail(Exit::Param, "--series takes --trigger, not split triggers (--triggerN)", detail("series"));
    }
    if (p.split && v.isExplicit("channel")) {
        fail(Exit::Param, "With split triggers the inputs are those with --triggerN; --channel does not apply", detail("channel"), "Leave --channel out.");
    }
    if (!p.split && p.trig.channel == 0 && p.pre > 0) {
        fail(Exit::Param, "--pre-trigger needs a trigger source other than now", detail("pre_trigger", p.pre), "Give --trigger, or leave --pre-trigger out.");
    }
    if (!p.split && !p.trig.hasLevel() && v.isExplicit("level")) {
        // the old acquire wrote it into the comparator of input 1 and it did nothing (A22)
        fail(Exit::Param, "--level is not used with --trigger " + p.trigName, detail("level"), "Leave --level out, or trigger on an input or the external trigger.");
    }
    if (p.bits16 && !facts.adc16BitMode) {
        fail(Exit::Unsupported, facts.modelName + " has no 16 bit mode", detail("bits16"));
    }
    p.bits = p.bits16 ? 16 : facts.adcBits;

    // the inputs
    if (p.split) {
        for (int i = 1; i <= facts.adcChannels; ++i) {
            const std::string n1 = std::to_string(i);
            if (!v.isExplicit("trigger" + n1)) {
                continue;  // not captured, as acquire_p
            }
            Channel c;
            c.ch = i;
            c.trigName = v.get<std::string>("trigger" + n1);
            c.trig = triggerOf(c.trigName);
            c.level = v.isExplicit("level" + n1) ? v.get<double>("level" + n1) : 0.0;
            if (c.trig.channel == 0 && p.pre > 0) {
                fail(Exit::Param, "--pre-trigger needs a trigger source other than now (--trigger" + n1 + " now)", detail("pre_trigger", p.pre));
            }
            if (!c.trig.hasLevel() && v.isExplicit("level" + n1)) {
                fail(Exit::Param, "--level" + n1 + " is not used with --trigger" + n1 + " " + c.trigName, detail(("level" + n1).c_str()));
            }
            p.chans.push_back(c);
        }
        // a level belongs to the comparator of the source input, not of the input it captures (P3):
        // two inputs that trigger on one source need one level
        for (size_t i = 0; i < p.chans.size(); ++i) {
            for (size_t j = i + 1; j < p.chans.size(); ++j) {
                const auto& a = p.chans[i];
                const auto& b = p.chans[j];
                if (a.trig.channel == b.trig.channel && a.trig.hasLevel() && a.level != b.level) {
                    fail(Exit::Param,
                         "--trigger" + std::to_string(a.ch) + " and --trigger" + std::to_string(b.ch) + " use one comparator (" +
                             (a.trig.channel > 0 ? "input " + std::to_string(a.trig.channel) : std::string("the external trigger")) + ") with two levels",
                         detail(("level" + std::to_string(b.ch)).c_str()), "Give them the same level.");
                }
            }
        }
    } else {
        for (const int ch : selectedChannels(ctx, v)) {
            Channel c;
            c.ch = ch;
            p.chans.push_back(c);
        }
    }
    p.hv.assign(static_cast<size_t>(facts.adcChannels), false);
    p.dc.assign(static_cast<size_t>(facts.adcChannels), false);
    for (int i = 0; i < facts.adcChannels; ++i) {
        const std::string n1 = std::to_string(i + 1);
        if (facts.adcLvHv) {
            p.hv[static_cast<size_t>(i)] = optionString(v, "gain" + n1).value_or(optionString(v, "gain").value_or("lv")) == "hv";
        }
        if (facts.adcAcDc) {
            p.dc[static_cast<size_t>(i)] = optionString(v, "coupling" + n1).value_or(optionString(v, "coupling").value_or("ac")) == "dc";
        }
    }
    for (auto& c : p.chans) {
        c.hv = p.hv[static_cast<size_t>(c.ch - 1)];
        if (facts.adcAcDc) {
            c.dc = p.dc[static_cast<size_t>(c.ch - 1)];
        }
    }
    // the trigger level within the input range (librp would clamp it)
    const auto checkLevel = [&](const Trigger& t, double lv, const std::string& option) {
        if (t.channel > 0) {
            if (const auto r = board::adcInputRange(ctx, t.channel, p.hv[static_cast<size_t>(t.channel - 1)])) {
                rp::cli::requireInRange(option, lv, *r, "the input range of input " + std::to_string(t.channel));
            }
        } else if (t.channel == -1) {
            if (const auto r = board::extTriggerLevel(ctx)) {
                rp::cli::requireInRange(option, lv, *r, "the external trigger");
            } else if (v.isExplicit(option)) {
                fail(Exit::Unsupported, facts.modelName + " has no level for the external trigger (a logic input)", detail(option.c_str()),
                     "Leave --" + option + " out with an ext_ trigger.");
            }
        }
    };
    bool external = false;
    if (p.split) {
        for (const auto& c : p.chans) {
            checkLevel(c.trig, c.level, "level" + std::to_string(c.ch));
            external = external || c.trig.channel == -1;
        }
    } else {
        checkLevel(p.trig, p.level, "level");
        external = p.trig.channel == -1;
    }
    if (v.has("debounce") && !external) {
        fail(Exit::Param, "--debounce is for the external trigger (ext_pe, ext_ne, ext_ae)", detail("debounce"));
    }
    return p;
}

// The scale of the calibrated counts of librp: volts = counts * fullScale / 2^(bits-1) * gain + offset
// (acq_GetDataV with cmn_convertToVoltSigned).
auto scaleOf(rp::scope::Hw& api, int ch, int bits) -> std::pair<double, double> {
    float fullScale = 0, gainV = 0, offset = 0;
    RP_CLI_TRY(api.AcqGetGainV(rpChannel(ch), &gainV));
    RP_CLI_TRY(api.AcqGetOffset(rpChannel(ch), &offset));
    RP_CLI_TRY_HP(api.adcFullScaleV(&fullScale));
    return {static_cast<double>(fullScale) / std::ldexp(1.0, bits - 1) * gainV, offset};
}

// The board for the plan: everything up to arming the trigger; the cleanup stops it again.
auto setup(Plan& p, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api, const std::function<void(const char*)>& step) -> void {
    const board::BoardFacts& facts = ctx.facts();
    board::requireFpga(kImage, "rp-acquire", &out, api.root());
    step("the FPGA is free");
    holdLock("fast_adc", "rp-acquire", out, api.root());
    initApi(api, v.has("debug_registers"), out);
    step("librp");

    // the ADC chip of the 250-12 is configured over SPI, as by the old tool
    api.configureAdcChip();
    // the calibration first: read from the EEPROM once (0.8 s); the reset of the acquisition
    // below uses it instead of reading it again
    if (api.calibInit() != 0) {
        fail(Exit::Hw, "Cannot read the calibration from the EEPROM (rp_CalibInit)", Json::object(), "Check it with 'calib -r'; --calibration false captures without it.");
    }
    step("the calibration read");
    // every setting of the acquisition to its default (averaging on, filters bypassed, no AXI, ...):
    // what a web application left does not change the capture
    RP_CLI_TRY(api.AcqReset());
    step("the acquisition reset");

    rp::scope::AxiRegion region;
    std::vector<uint32_t> axiAt;  // the buffer of every input
    std::optional<rp::scope::AxiMemLock> axiLock;
    if (p.axi) {
        api.AcqAxiGetMemoryRegion(&region.start, &region.size);
        const uint64_t max = region.size / (2ull * facts.adcChannels) / 8 * 8;
        if (max == 0) {
            fail(Exit::Unsupported, "No DMA buffer for --axi on this board (rp_AcqAxiGetMemoryRegion)", detail("axi"));
        }
        if (p.bufferSamples > max) {
            fail(Exit::Range, "--samples " + std::to_string(p.n) + " is more than the " + std::to_string(max) + " the DMA buffer holds per input",
                 detail("samples", p.n), "Give at most " + std::to_string(max) + " samples.");
        }
        // the buffers go where no output plays from (rp-generate --axi keeps its waveform there after
        // it ended): the FPGA registers say where; the lock is held until the inputs are enabled
        axiLock.emplace(api.root());
        const auto others = rp::scope::axiInUse(api, api.root(), 0, true);
        auto used = others;
        const uint64_t bytes = uint64_t(p.bufferSamples) * 2;
        for (int i = 0; i < facts.adcChannels; ++i) {
            const auto at = rp::scope::axiPlace(region, used, bytes, rp::scope::kAxiAlign, false);
            if (!at) {
                rp::scope::axiNoRoom(bytes * static_cast<uint64_t>(facts.adcChannels), region, others, "samples");
            }
            axiAt.push_back(*at);
            rp::scope::AxiUse mine;
            mine.channel = i + 1;
            mine.start = *at;
            mine.end = static_cast<uint32_t>(*at + bytes);
            used.push_back(mine);
        }
        RP_CLI_TRY(api.AcqResetFpga());
    }
    if (facts.adc16BitMode) {
        RP_CLI_TRY(api.AcqSet16BitMode(p.bits16));
    }
    // once for all inputs, before a split mode: on the 4-Input a write of one input clears the
    // averaging of inputs 3 and 4 in the split mode (scope audit 3.3)
    RP_CLI_TRY(api.AcqSetAveraging(p.averaging));

    // calibration and the FPGA filters, as the old tool (the calibration was read before the reset)
    for (int i = 0; i < facts.adcChannels; ++i) {
        RP_CLI_TRY(api.AcqSetBypassFilter(static_cast<rp_channel_t>(i), v.has("bypass")));
    }
    if (api.applyAcqCalibration(p.calibration, v.has("equalization"), v.has("shaping")) != 0) {
        fail(Exit::Hw, "Cannot apply the calibration (rp_CalibrationSetParams)");
    }
    for (int i = 0; i < facts.adcChannels; ++i) {
        const auto c = static_cast<rp_channel_t>(i);
        if (api.adcCalibInFpga()) {
            RP_CLI_TRY(api.AcqSetCalibInFPGA(c));
        }
        if (facts.adcAcDc) {
            RP_CLI_TRY(api.AcqSetAC_DC(c, p.dc[static_cast<size_t>(i)] ? RP_DC : RP_AC));
        }
        if (facts.adcLvHv) {
            RP_CLI_TRY(api.AcqSetGain(c, p.hv[static_cast<size_t>(i)] ? RP_HIGH : RP_LOW));
        }
    }
    if (v.has("debounce")) {
        RP_CLI_TRY(api.AcqSetExtTriggerDebouncerUs(v.get<rp::cli::Duration>("debounce").seconds() * 1e6));
    }
    if (v.has("trigger_out")) {
        const bool adc = v.get<std::string>("trigger_out") == "adc";
        if (adc) {
            RP_CLI_TRY(api.SetSourceTrigOutput(OUT_TR_ADC));
        }
        RP_CLI_TRY(api.SetDpinEnableTrigOutput(adc));
    }

    // the capture
    const uint32_t after = static_cast<uint32_t>(p.n - p.pre);
    if (p.axi) {
        RP_CLI_TRY(api.AcqAxiSetDecimationFactor(static_cast<uint32_t>(p.dec)));
        for (int i = 0; i < facts.adcChannels; ++i) {
            const auto c = static_cast<rp_channel_t>(i);
            RP_CLI_TRY(api.AcqAxiSetTriggerDelay(c, static_cast<int32_t>(after)));
            RP_CLI_TRY(api.AcqAxiSetBufferSamples(c, axiAt[static_cast<size_t>(i)], p.bufferSamples));
            RP_CLI_TRY(api.AcqAxiEnable(c, true));
        }
        axiLock.reset();  // the registers show the buffers now
    }
    if (p.split) {
        // as acquire_p: the split mode, then per input its decimation and delay, in the order 1..4:
        // on the 4-Input a write of input 1 also lands in input 3 (scope audit 3.2)
        RP_CLI_TRY(api.AcqSetSplitTrigger(true));
        for (const auto& c : p.chans) {
            RP_CLI_TRY(api.AcqSetDecimationFactorCh(rpChannel(c.ch), static_cast<uint32_t>(p.dec)));
            RP_CLI_TRY(api.AcqSetTriggerDelayDirectCh(rpChannel(c.ch), after));
        }
        // the level into the comparator of the source (P3: acquire_p wrote the captured input's)
        for (const auto& c : p.chans) {
            if (c.trig.channel > 0) {
                RP_CLI_TRY(api.AcqSetTriggerLevel(static_cast<rp_channel_trigger_t>(c.trig.channel - 1), static_cast<float>(c.level)));
            } else if (c.trig.channel == -1 && board::extTriggerLevel(ctx)) {
                RP_CLI_TRY(api.SetExternalTriggerLevel(static_cast<float>(c.level)));
            }
        }
    } else {
        RP_CLI_TRY(api.AcqSetDecimationFactor(static_cast<uint32_t>(p.dec)));
        RP_CLI_TRY(api.AcqSetTriggerDelayDirect(after));
        if (p.trig.channel > 0) {
            RP_CLI_TRY(api.AcqSetTriggerLevel(static_cast<rp_channel_trigger_t>(p.trig.channel - 1), static_cast<float>(p.level)));
        } else if (p.trig.channel == -1 && board::extTriggerLevel(ctx)) {
            RP_CLI_TRY(api.SetExternalTriggerLevel(static_cast<float>(p.level)));
        }
    }
    if (v.isExplicit("hysteresis")) {
        RP_CLI_TRY(api.AcqSetTriggerHyst(static_cast<float>(v.get<double>("hysteresis"))));
    }

    const int adcChannels = facts.adcChannels;
    const bool axi = p.axi;
    const bool split = p.split;
    out.onCleanup("stop the acquisition", [&api, axi, adcChannels, split] {
        if (split) {
            for (int i = 0; i < adcChannels; ++i) {
                const auto c = static_cast<rp_channel_t>(i);
                api.AcqSetTriggerSrcCh(c, RP_TRIG_SRC_DISABLED);
                api.AcqStopCh(c);
            }
        }
        api.AcqStop();
        if (!split) {
            // rp_AcqStop alone leaves the trigger armed and a later edge would still capture (scope
            // audit 3.1); source 0 is not taken by the FPGA (a zero byte means "no change",
            // rp_trig_src.v): only the reset of the write state machine disarms it
            api.AcqResetFpga();
        }
        if (axi) {
            for (int i = 0; i < adcChannels; ++i) {
                api.AcqAxiEnable(static_cast<rp_channel_t>(i), false);
            }
        }
        if (split) {
            // the last write: the old acquire does not touch the split mode, and with it left on its
            // input 2 runs with its own decimation and delay (as after the stock acquire_p, which
            // never turns it off). librp (a2830be11) also resets the write state machines here, so
            // that the mode goes off for an input still waiting for its trigger.
            api.AcqSetSplitTrigger(false);
        }
    });
    step("set up");
}

// One capture: arm, wait for the trigger and the end, stop, read the counts of every input.
struct Shot {
    double waited = 0;
    std::optional<uint64_t> triggerNs;
};

auto shoot(Plan& p, rp::scope::Hw& api, rp::cli::Output& out, bool first) -> Shot {
    Shot shot;
    const auto deadline = rp::cli::Deadline::after(p.timeout);
    const auto t0 = std::chrono::steady_clock::now();
    const auto trigCh = static_cast<rp_channel_t>(p.trig.channel > 0 ? p.trig.channel - 1 : 0);
    const auto waitInt = [&](const std::function<int(int)>& read, const std::string& name) {
        for (;;) {
            rp::cli::checkInterrupted();
            if (deadline.expired()) {
                rp::cli::waitUntil([] { return false; }, deadline, name);  // E_TIMEOUT with the details
            }
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline.remaining()).count();
            const int r = read(static_cast<int>(std::clamp<long long>(ms, 1, 100)));
            if (r == RP_OK) {
                return;
            }
            if (r != RP_ETIM) {
                RP_CLI_TRY(r);
            }
        }
    };
    if (p.split) {
        for (const auto& c : p.chans) {
            RP_CLI_TRY(api.AcqStartCh(rpChannel(c.ch)));
        }
        if (p.pre > 0) {
            for (const auto& c : p.chans) {
                rp::cli::waitUntil(
                    [&] {
                        uint32_t count = 0;
                        api.AcqGetPreTriggerCounterCh(rpChannel(c.ch), &count);
                        return count >= p.pre;
                    },
                    deadline, "the samples before the trigger of input " + std::to_string(c.ch));
            }
        }
        for (const auto& c : p.chans) {
            RP_CLI_TRY(api.AcqSetTriggerSrcCh(rpChannel(c.ch), c.trig.source));
        }
        for (auto& c : p.chans) {
            const auto ch = rpChannel(c.ch);
            char w[112];
            std::snprintf(w, sizeof(w), "the trigger of input %d (%s at %g V)", c.ch, c.trigName.c_str(), c.level);
            const std::string fillName = "the end of the capture of input " + std::to_string(c.ch);
            if (p.interrupts) {
                waitInt([&api, ch](int ms) { return api.AcqIntTriggerReadCh(ch, ms); }, w);
                waitInt([&api, ch](int ms) { return api.AcqIntFillReadCh(ch, ms); }, fillName);
            } else {
                rp::cli::waitUntil(
                    [&api, ch] {
                        rp_acq_trig_state_t st = RP_TRIG_STATE_WAITING;
                        api.AcqGetTriggerStateCh(ch, &st);
                        return st == RP_TRIG_STATE_TRIGGERED;
                    },
                    deadline, w);
                rp::cli::waitUntil(
                    [&api, ch] {
                        bool full = false;
                        api.AcqGetBufferFillStateCh(ch, &full);
                        return full;
                    },
                    deadline, fillName);
            }
            RP_CLI_TRY(api.AcqStopCh(ch));
            c.waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            RP_CLI_TRY(api.AcqGetWritePointerAtTrigCh(ch, &c.pos));
            c.pos = static_cast<uint32_t>((c.pos + board::kAdcBufferSamples - p.pre) % board::kAdcBufferSamples);
            uint64_t ns = 0;
            if (api.AcqGetTimestamp(ch, &ns) == RP_OK) {
                c.triggerNs = ns;
            }
        }
    } else {
        RP_CLI_TRY(api.AcqStart());
        if (p.pre > 0) {
            // the samples before the trigger must be in the buffer before the trigger is armed
            rp::cli::waitUntil(
                [&] {
                    uint32_t count = 0;
                    api.AcqGetPreTriggerCounter(&count);
                    return count >= p.pre;
                },
                deadline, "the samples before the trigger");
        }
        RP_CLI_TRY(api.AcqSetTriggerSrc(p.trig.source));
        char what[96];
        if (p.trig.hasLevel()) {
            std::snprintf(what, sizeof(what), "the trigger (%s at %g V)", p.trigName.c_str(), p.level);
        } else {
            std::snprintf(what, sizeof(what), "the trigger (%s)", p.trigName.c_str());
        }
        if (p.interrupts) {
            waitInt([&api](int ms) { return api.AcqIntTriggerRead(ms); }, what);
            waitInt([&api](int ms) { return api.AcqIntFillRead(ms); }, "the end of the capture");
        } else {
            rp::cli::waitUntil(
                [&] {
                    rp_acq_trig_state_t s = RP_TRIG_STATE_WAITING;
                    api.AcqGetTriggerState(&s);
                    return s == RP_TRIG_STATE_TRIGGERED;
                },
                deadline, what);
            rp::cli::waitUntil(
                [&] {
                    bool full = false;
                    if (p.axi) {
                        api.AcqAxiGetBufferFillState(trigCh, &full);
                    } else {
                        api.AcqGetBufferFillState(&full);
                    }
                    return full;
                },
                deadline, "the end of the capture");
        }
        RP_CLI_TRY(api.AcqStop());
        uint64_t ns = 0;
        if (api.AcqGetTimestamp(trigCh, &ns) == RP_OK) {
            shot.triggerNs = ns;
        }
    }
    shot.waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    // the samples: once, as calibrated counts; volts by their scale
    uint32_t commonPos = 0;
    if (!p.split) {
        if (p.axi) {
            RP_CLI_TRY(api.AcqAxiGetWritePointerAtTrig(trigCh, &commonPos));
            // the position in the buffer of the input (bufferSamples, not 16384: A9)
            commonPos = static_cast<uint32_t>((uint64_t(commonPos) + p.bufferSamples - p.pre % p.bufferSamples) % p.bufferSamples);
        } else {
            RP_CLI_TRY(api.AcqGetWritePointerAtTrig(&commonPos));
            commonPos = static_cast<uint32_t>((commonPos + board::kAdcBufferSamples - p.pre) % board::kAdcBufferSamples);
        }
    }
    for (auto& c : p.chans) {
        if (!p.split) {
            c.pos = commonPos;
        }
        const uint32_t pos = c.pos;
        c.counts.assign(p.n, 0);
        uint32_t size = static_cast<uint32_t>(p.n);
        if (p.axi) {
            RP_CLI_TRY(api.AcqAxiGetDataRaw(rpChannel(c.ch), pos, &size, c.counts.data()));
        } else if (p.calibration) {
            RP_CLI_TRY(api.AcqGetDataRawWithCalib(rpChannel(c.ch), pos, &size, c.counts.data()));
        } else {
            RP_CLI_TRY(api.AcqGetDataRaw(rpChannel(c.ch), pos, &size, c.counts.data()));
        }
        if (!first) {
            continue;  // the scale is the same for every capture of a series
        }
        std::tie(c.scale, c.offset) = scaleOf(api, c.ch, p.bits);
        // the scale against the volts of librp on the first samples: a mismatch is fitted
        const uint32_t m = static_cast<uint32_t>(std::min<uint64_t>(p.n, 4096));
        std::vector<float> volts(m);
        uint32_t vsize = m;
        if (p.axi) {
            RP_CLI_TRY(api.AcqAxiGetDataV(rpChannel(c.ch), pos, &vsize, volts.data()));
        } else {
            RP_CLI_TRY(api.AcqGetDataV(rpChannel(c.ch), pos, &vsize, volts.data()));
        }
        double worst = 0;
        for (uint32_t i = 0; i < vsize; ++i) {
            worst = std::max(worst, std::fabs(c.counts[i] * c.scale + c.offset - volts[i]));
        }
        if (worst > 2 * std::fabs(c.scale) + 1e-6) {
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (uint32_t i = 0; i < vsize; ++i) {
                sx += c.counts[i];
                sy += volts[i];
                sxx += static_cast<double>(c.counts[i]) * c.counts[i];
                sxy += static_cast<double>(c.counts[i]) * volts[i];
            }
            const double den = vsize * sxx - sx * sx;
            Json d = Json::object();
            d["channel"] = c.ch;
            d["difference_v"] = worst;
            if (den > 0) {
                c.scale = (vsize * sxy - sx * sy) / den;
                c.offset = (sy - c.scale * sx) / vsize;
                out.warn("input " + std::to_string(c.ch) + ": the counts of librp do not follow its volts by the expected scale; the scale was fitted", d);
            } else {
                out.warn("input " + std::to_string(c.ch) + ": the counts of librp do not follow its volts by the expected scale", d);
            }
        }
    }
    return shot;
}

auto setSettings(rp::cli::Output& out, const SettingsFields& f, const Plan& p, const board::BoardFacts& facts) -> void {
    out.set(f.samples, p.n);
    out.set(f.decimation, p.dec);
    out.set(f.rateHz, p.rate);
    out.set(f.trigger, p.split ? Json() : Json(p.trigName));
    out.set(f.levelV, p.split || !p.trig.hasLevel() ? Json() : Json(p.level));
    out.set(f.split, p.split);
    out.set(f.preTrigger, p.pre);
    out.set(f.axi, p.axi);
    out.set(f.bits16, p.bits16);
    out.set(f.calibration, p.calibration);
    out.set(f.averaging, p.averaging);
    for (size_t i = 0; i < p.chans.size(); ++i) {
        const auto& c = p.chans[i];
        out.set(f.channel, {i}, c.ch);
        out.set(f.gain, {i}, facts.adcLvHv ? Json(c.hv ? "hv" : "lv") : Json());
        out.set(f.coupling, {i}, c.dc ? Json(*c.dc ? "dc" : "ac") : Json());
        out.set(f.chTrigger, {i}, p.split ? Json(c.trigName) : Json());
        out.set(f.chLevelV, {i}, p.split && c.trig.hasLevel() ? Json(c.level) : Json());
    }
}

auto binInfo(const Plan& p, const board::BoardFacts& facts) -> bin_lib::FileInfo {
    bin_lib::FileInfo info;
    info.source = bin_lib::Source::ADC;
    info.clock = facts.adcRateHz;
    info.decimation = static_cast<uint32_t>(p.dec);
    info.startTime = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    info.flags = (p.split || p.trig.channel != 0) ? bin_lib::FILE_FLAG_TRIGGER_MODE : 0;
    for (const auto& c : p.chans) {
        bin_lib::ChannelInfo ci;
        ci.id = static_cast<uint8_t>(c.ch);
        ci.type = bin_lib::SampleType::INT16;
        ci.flags = static_cast<uint16_t>(bin_lib::CHANNEL_FLAG_SCALE | (p.calibration ? bin_lib::CHANNEL_FLAG_CALIBRATED : 0));
        ci.adcBits = static_cast<uint8_t>(p.bits);
        ci.gain = facts.adcLvHv ? (c.hv ? bin_lib::InputGain::HV : bin_lib::InputGain::LV) : bin_lib::InputGain::UNKNOWN;
        ci.voltsPerCount = static_cast<float>(c.scale);
        ci.offsetV = static_cast<float>(c.offset);
        info.channels.push_back(ci);
    }
    return info;
}

auto stepper(rp::cli::Output& out) -> std::function<void(const char*)> {
    const auto start = std::chrono::steady_clock::now();
    return [&out, start](const char* what) {
        char m[96];
        std::snprintf(m, sizeof(m), "%7.1f ms  %s", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), what);
        out.debug(m);
    };
}

// --- capture ---------------------------------------------------------------------------------

auto captureAction(const Acquire& a, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    const board::BoardFacts& facts = ctx.facts();
    Plan p = makePlan(ctx, v, false);
    const auto target = files::outputTarget(v, a.out);
    const auto step = stepper(out);
    setup(p, ctx, v, out, api, step);
    const Shot shot = shoot(p, api, out, true);
    step("captured and read");

    const auto& f = a.capture;
    setSettings(out, f.settings, p, facts);
    out.set(f.waitedS, shot.waited);
    out.set(f.triggerTimeNs, p.split || !shot.triggerNs ? Json() : Json(*shot.triggerNs));
    std::vector<stats::Summary> summaries;
    for (size_t i = 0; i < p.chans.size(); ++i) {
        const auto& c = p.chans[i];
        out.set(f.chWaitedS, {i}, p.split ? Json(c.waited) : Json());
        out.set(f.chTriggerTimeNs, {i}, p.split && c.triggerNs ? Json(*c.triggerNs) : Json());
        summaries.push_back(stats::summarize(stats::Signal::counts(c.counts.data(), c.counts.size(), p.rate, c.scale, c.offset, p.bits)));
        stats::write(out, f.stats, i, summaries.back());
    }
    step("summarized");

    files::FileList list(out, a.out);
    const uint64_t n = p.n;
    if (target) {
        const uint64_t expected = target->format == files::Format::Bin ? 64 + 32 * p.chans.size() + p.chans.size() * (48 + 2 * n + 8)
                                                                        : (n + 1) * (16 + 16 * p.chans.size());
        auto sink = files::Sink::open(*target, expected);
        if (target->format == files::Format::Bin) {
            files::BinWriter w(*sink, binInfo(p, facts));
            for (size_t i = 0; i < p.chans.size(); ++i) {
                w.append(static_cast<uint8_t>(i), p.chans[i].counts.data(), n);
            }
        } else {
            std::vector<files::CsvWriter::Column> cols = {{"time", "s"}};
            for (const auto& c : p.chans) {
                cols.push_back({"ch" + std::to_string(c.ch), "V"});
            }
            files::CsvWriter w(*sink, cols);
            std::vector<double> row(cols.size());
            for (uint64_t s = 0; s < n; ++s) {
                rp::cli::checkInterrupted();
                row[0] = (static_cast<double>(s) - static_cast<double>(p.pre)) / p.rate;
                for (size_t i = 0; i < p.chans.size(); ++i) {
                    row[i + 1] = p.chans[i].counts[s] * p.chans[i].scale + p.chans[i].offset;
                }
                w.row(row.data(), row.size());
            }
            w.flush();
        }
        list.add(sink->commit());
    }

    if (!out.isJson()) {
        std::FILE* t = out.text();
        if (target) {
            // the samples went to the file: a summary per input
            std::fprintf(t, "%llu samples per input at %g Hz, trigger %s\n", static_cast<unsigned long long>(n), p.rate, p.split ? "split" : p.trigName.c_str());
            for (size_t i = 0; i < p.chans.size(); ++i) {
                const auto& s = summaries[i];
                std::fprintf(t, "IN%d: min %.4f V, max %.4f V, mean %.4f V, rms %.4f V", p.chans[i].ch, s.minV, s.maxV, s.meanV, s.rmsV);
                if (s.frequencyHz) {
                    std::fprintf(t, ", %.6g Hz", *s.frequencyHz);
                }
                if (s.clippedSamples > 0) {
                    std::fprintf(t, ", %llu samples clipped", static_cast<unsigned long long>(s.clippedSamples));
                }
                std::fprintf(t, "\n");
            }
        } else {
            // as the old tool with -o: a line per sample, a column per input
            for (uint64_t s = 0; s < n; ++s) {
                for (size_t i = 0; i < p.chans.size(); ++i) {
                    std::fprintf(t, i == 0 ? "%f" : " %f", p.chans[i].counts[s] * p.chans[i].scale + p.chans[i].offset);
                }
                std::fputc('\n', t);
            }
        }
    }
    return 0;
}

// --- series ----------------------------------------------------------------------------------

auto seriesAction(const Acquire& a, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    const board::BoardFacts& facts = ctx.facts();
    Plan p = makePlan(ctx, v, true);
    const uint64_t count = v.get<uint64_t>("count");
    const double interval = v.get<rp::cli::Duration>("interval").seconds();
    const auto target = files::outputTarget(v, a.out);
    const auto step = stepper(out);
    setup(p, ctx, v, out, api, step);

    const auto& f = a.series;
    setSettings(out, f.settings, p, facts);
    out.set(f.count, count);
    out.set(f.intervalS, interval);

    // the file is open from the first capture on: the samples go there one capture after the other
    std::unique_ptr<files::Sink> sink;
    std::unique_ptr<files::BinWriter> bin;
    std::unique_ptr<files::CsvWriter> csv;
    const uint64_t n = p.n;
    files::FileList list(out, a.seriesOut);

    const auto start = std::chrono::steady_clock::now();
    std::optional<uint64_t> firstNs, lastNs;
    for (size_t k = 0; k < count; ++k) {
        // the least interval from the start of one capture to the next
        const auto due = start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(interval * static_cast<double>(k)));
        while (std::chrono::steady_clock::now() < due) {
            rp::cli::checkInterrupted();
            std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(due - std::chrono::steady_clock::now(), std::chrono::milliseconds(50)));
        }
        const Shot shot = shoot(p, api, out, k == 0);
        if (k == 0) {
            firstNs = shot.triggerNs;
        }
        const double offset = shot.triggerNs && firstNs ? static_cast<double>(*shot.triggerNs - *firstNs) * 1e-9 : 0.0;
        out.set(f.index, {k}, static_cast<uint64_t>(k));
        out.set(f.triggerTimeNs, {k}, shot.triggerNs ? *shot.triggerNs : uint64_t(0));
        out.set(f.triggerOffsetS, {k}, offset);
        out.set(f.waitedS, {k}, shot.waited);
        std::vector<stats::Summary> summaries;
        for (size_t i = 0; i < p.chans.size(); ++i) {
            const auto& c = p.chans[i];
            out.set(f.chChannel, {k, i}, c.ch);
            summaries.push_back(stats::summarize(stats::Signal::counts(c.counts.data(), c.counts.size(), p.rate, c.scale, c.offset, p.bits)));
            stats::write(out, f.stats, std::vector<size_t>{k, i}, summaries.back());
        }
        if (target) {
            if (!sink) {
                const uint64_t expected = target->format == files::Format::Bin ? 64 + 32 * p.chans.size() + count * p.chans.size() * (48 + 2 * n + 8)
                                                                                : count * n * (16 + 16 * (p.chans.size() + 1)) + 64;
                sink = files::Sink::open(*target, expected);
                if (target->format == files::Format::Bin) {
                    bin = std::make_unique<files::BinWriter>(*sink, binInfo(p, facts));
                } else {
                    std::vector<files::CsvWriter::Column> cols = {{"capture", ""}, {"time", "s"}};
                    for (const auto& c : p.chans) {
                        cols.push_back({"ch" + std::to_string(c.ch), "V"});
                    }
                    csv = std::make_unique<files::CsvWriter>(*sink, cols);
                }
            }
            if (bin) {
                // the samples between two captures on the time line of the file: from the FPGA
                // clock at their triggers (wait; the BIN file has no other gap kind for them)
                uint64_t wait = 0;
                if (k > 0 && shot.triggerNs && lastNs) {
                    const double between = static_cast<double>(*shot.triggerNs - *lastNs) * 1e-9 * p.rate;
                    wait = between > static_cast<double>(n) ? static_cast<uint64_t>(std::llround(between)) - n : 0;
                }
                for (size_t i = 0; i < p.chans.size(); ++i) {
                    bin->append(static_cast<uint8_t>(i), p.chans[i].counts.data(), n, 0, static_cast<uint32_t>(k), wait);
                }
            } else {
                std::vector<double> row(p.chans.size() + 2);
                for (uint64_t s = 0; s < n; ++s) {
                    rp::cli::checkInterrupted();
                    row[0] = static_cast<double>(k);
                    row[1] = offset + (static_cast<double>(s) - static_cast<double>(p.pre)) / p.rate;
                    for (size_t i = 0; i < p.chans.size(); ++i) {
                        row[i + 2] = p.chans[i].counts[s] * p.chans[i].scale + p.chans[i].offset;
                    }
                    csv->row(row.data(), row.size());
                }
            }
        }
        lastNs = shot.triggerNs;
        if (!out.isJson()) {
            std::FILE* t = out.text();
            std::fprintf(t, "#%llu at %+.9f s:", static_cast<unsigned long long>(k), offset);
            for (size_t i = 0; i < p.chans.size(); ++i) {
                const auto& s = summaries[i];
                std::fprintf(t, " IN%d mean %.4f V pp %.4f V", p.chans[i].ch, s.meanV, s.peakToPeakV);
                if (s.frequencyHz) {
                    std::fprintf(t, " %.6g Hz", *s.frequencyHz);
                }
                std::fprintf(t, i + 1 < p.chans.size() ? ";" : "\n");
            }
        }
    }
    step("series done");
    if (csv) {
        csv->flush();
        csv.reset();
    }
    bin.reset();
    if (sink) {
        list.add(sink->commit());
    }
    return 0;
}

// --- status ----------------------------------------------------------------------------------

auto statusAction(const Acquire& a, const board::Context& ctx, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    const auto& f = a.status;
    const auto st = board::readFpgaState(api.root());
    out.set(f.image, st.image ? Json(*st.image) : Json());
    auto holders = board::fpgaHolders(st, kImage, "rp-acquire");
    for (const auto& h : st.locks) {
        const Json* sub = h.details.find("subsystem");
        if (sub != nullptr && sub->isString() && (sub->asString() == "fast_adc" || sub->asString() == "board")) {
            holders.push_back(h);
        }
    }
    // the image itself is not a holder of the acquisition here: the fields below say it
    holders.erase(std::remove_if(holders.begin(), holders.end(), [](const board::Holder& h) { return h.kind == "fpga_image"; }), holders.end());
    out.set(f.busyBy, holders.empty() ? Json() : Json(holders.front().message));
    const bool imageOk = st.applied && st.base.value_or(st.image.value_or("")) == kImage;
    std::string text = "image " + st.image.value_or("none") + (holders.empty() ? ", free" : ", busy: " + holders.front().message);
    if (!imageOk) {
        for (const auto& field : {f.triggerSource, f.triggerState, f.split, f.decimation, f.averaging, f.bufferFull, f.triggerOut}) {
            out.set(field, Json());
        }
        out.result()["dma"] = Json::array();
        out.warn("The " + std::string(kImage) + " image is not loaded: the acquisition registers can not be read");
        if (!out.isJson()) {
            std::fprintf(out.text(), "%s\n", text.c_str());
        }
        return 0;
    }
    initApi(api, false, out);
    (void)ctx;
    rp_acq_trig_src_t src = RP_TRIG_SRC_DISABLED;
    rp_acq_trig_state_t state = RP_TRIG_STATE_WAITING;
    bool split = false, averaging = false, full = false, dpin = false;
    uint32_t dec = 0;
    rp_outTiggerMode_t mode = OUT_TR_ADC;
    RP_CLI_TRY(api.AcqGetTriggerSrc(&src));
    RP_CLI_TRY(api.AcqGetTriggerState(&state));
    RP_CLI_TRY(api.AcqGetSplitTrigger(&split));
    RP_CLI_TRY(api.AcqGetDecimationFactor(&dec));
    RP_CLI_TRY(api.AcqGetAveraging(&averaging));
    RP_CLI_TRY(api.AcqGetBufferFillState(&full));
    RP_CLI_TRY(api.GetDpinEnableTrigOutput(&dpin));
    RP_CLI_TRY(api.GetSourceTrigOutput(&mode));
    const std::string trigOut = !dpin ? "off" : mode == OUT_TR_DAC ? "dac" : "adc";
    out.set(f.triggerSource, triggerName(src));
    out.set(f.triggerState, state == RP_TRIG_STATE_TRIGGERED ? "triggered" : "waiting");
    out.set(f.split, split);
    out.set(f.decimation, static_cast<uint64_t>(dec));
    out.set(f.averaging, averaging);
    out.set(f.bufferFull, full);
    out.set(f.triggerOut, trigOut);
    rp_axi_range_t ranges[RP_AXI_MAX_RANGES];
    uint32_t count = RP_AXI_MAX_RANGES;
    const int rc = api.AxiGetUsedRanges(ranges, &count);
    out.result()["dma"] = Json::array();
    if (rc == RP_OK) {
        for (uint32_t i = 0; i < count; ++i) {
            out.set(f.axiUser, {i}, ranges[i].user == RP_AXI_USER_GEN ? "output" : "input");
            out.set(f.axiChannel, {i}, static_cast<uint64_t>(ranges[i].channel) + 1);
            out.set(f.axiStart, {i}, static_cast<uint64_t>(ranges[i].start));
            out.set(f.axiEnd, {i}, static_cast<uint64_t>(ranges[i].end));
        }
    } else if (rc != RP_NOTS) {
        RP_CLI_TRY(rc);
    }
    if (!out.isJson()) {
        std::FILE* t = out.text();
        std::fprintf(t, "%s\n", text.c_str());
        std::fprintf(t, "trigger %s, %s; decimation %u, averaging %s; split %s; buffer %s; trigger output %s\n", triggerName(src).c_str(),
                     state == RP_TRIG_STATE_TRIGGERED ? "triggered" : "waiting", dec, averaging ? "on" : "off", split ? "on" : "off", full ? "full" : "not full",
                     trigOut.c_str());
        for (uint32_t i = 0; rc == RP_OK && i < count; ++i) {
            std::fprintf(t, "DMA: %s %d at 0x%08X-0x%08X\n", ranges[i].user == RP_AXI_USER_GEN ? "output" : "input", static_cast<int>(ranges[i].channel) + 1,
                         ranges[i].start, ranges[i].end);
        }
    }
    return 0;
}

}  // namespace

auto run(const Acquire& a, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    if (!ctx.available()) {
        fail(Exit::Hw, ctx.problem() ? ctx.problem()->message : "The board model could not be read");
    }
    const std::string& action = v.action();
    if (action == "status") {
        return statusAction(a, ctx, out, api);
    }
    if (action == "series") {
        return seriesAction(a, ctx, v, out, api);
    }
    return captureAction(a, ctx, v, out, api);
}

}  // namespace acqtool
