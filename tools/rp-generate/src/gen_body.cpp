/**
 * @brief The actions of rp-generate: set, status, stop, start, trigger.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_body.h"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <memory>
#include <numeric>
#include <optional>
#include <vector>

#include "arb_file.h"
#include "axi_mem.h"
#include "gen_core.h"
#include "session.h"
#include "acq_core.h"
#include "gen_state.h"
#include "hw.h"
#include "rp-cli/fpga.h"
#include "rp-cli/locks.h"
#include "rp-cli/rp_codes.h"

namespace gentool {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;
using rp::scope::rpChannel;
using rp::scope::tryOptional;
using rp::scope::holdLock;
using rp::scope::initApi;
using rp::scope::kImage;

namespace {

auto selectedChannels(const board::Context& ctx, const Values& v, bool required) -> std::vector<int> {
    const auto choices = board::dacChannels(ctx);
    if (!v.has("channel")) {
        if (required) {
            Json d = Json::object();
            d["option"] = "channel";
            fail(Exit::Param, "--channel is needed to set a signal", d, "Give the output: --channel 1, 2 or all.");
        }
    } else if (v.get<std::string>("channel") != "all") {
        return {std::stoi(v.get<std::string>("channel"))};
    }
    std::vector<int> all;
    for (const auto& c : choices) {
        all.push_back(std::stoi(c));
    }
    return all;
}



[[noreturn]] auto paramError(const std::string& message, const char* option, const std::string& remedy = {}) -> void {
    Json d = Json::object();
    d["option"] = option;
    fail(Exit::Param, message, d, remedy);
}

auto pidTag(const char* what) -> std::string {
    return std::string(what) + " (pid " + std::to_string(::getpid()) + ")";
}



auto setCalibration(rp::scope::Hw& api, bool use) -> void {
    if (api.calibInit() != 0) {
        fail(Exit::Hw, "Cannot read the calibration from the EEPROM (rp_CalibInit)", Json::object(),
             "Check it with 'calib -r'; --calibration false generates without it.");
    }
    if (api.applyGenCalibration(use) != 0) {
        fail(Exit::Hw, "Cannot apply the calibration (rp_CalibrationSetParams)");
    }
}

// What the registers say besides the state file.
struct Regs {
    std::optional<bool> enabled;
    std::string state;
    std::optional<bool> tempProtection, tempAlarm;
};

auto fill(rp::cli::Output& out, const ChannelFields& f, size_t i, const ChannelState& s, const Regs& r) -> void {
    const auto str = [](const std::optional<std::string>& v) { return v ? Json(*v) : Json(); };
    const auto num = [](const std::optional<double>& v) { return v ? Json(*v) : Json(); };
    const auto flag = [](const std::optional<bool>& v) { return v ? Json(*v) : Json(); };
    out.set(f.channel, {i}, static_cast<uint64_t>(s.channel));
    out.set(f.enabled, {i}, flag(r.enabled));
    out.set(f.state, {i}, r.state);
    out.set(f.waveform, {i}, str(s.waveform));
    out.set(f.arb, {i}, str(s.arb ? s.arb : s.arbFile));
    out.set(f.frequencyHz, {i}, num(s.frequencyHz));
    out.set(f.sweepToHz, {i}, num(s.sweepToHz));
    out.set(f.sweepMode, {i}, str(s.sweepMode));
    out.set(f.sweepDir, {i}, str(s.sweepDir));
    out.set(f.amplitudeVpp, {i}, num(s.amplitudeVpp));
    out.set(f.offsetV, {i}, num(s.offsetV));
    out.set(f.phaseDeg, {i}, num(s.phaseDeg));
    out.set(f.dutyPct, {i}, num(s.dutyPct));
    out.set(f.riseTimeS, {i}, num(s.riseTimeS));
    out.set(f.fallTimeS, {i}, num(s.fallTimeS));
    out.set(f.load, {i}, str(s.load));
    out.set(f.gain, {i}, str(s.gain));
    out.set(f.trigger, {i}, str(s.trigger));
    out.set(f.burstCount, {i}, s.burstCount ? Json(*s.burstCount) : Json());
    out.set(f.burstRepetitions, {i}, s.burstRepetitions ? Json(*s.burstRepetitions) : Json());
    out.set(f.burstPeriodS, {i}, num(s.burstPeriodS));
    out.set(f.initLevelV, {i}, num(s.initLevelV));
    out.set(f.lastLevelV, {i}, num(s.lastLevelV));
    out.set(f.holdLast, {i}, flag(s.holdLast));
    out.set(f.debounceS, {i}, num(s.debounceS));
    out.set(f.tempProtection, {i}, flag(r.tempProtection ? r.tempProtection : s.tempProtection));
    out.set(f.tempAlarm, {i}, flag(r.tempAlarm));
    out.set(f.axi, {i}, flag(s.axi));
    out.set(f.calibration, {i}, flag(s.calibration));
    out.set(f.setBy, {i}, str(s.setBy));
    out.set(f.setAt, {i}, s.setAt ? Json(*s.setAt) : Json());
}

auto printText(std::FILE* f, const ChannelState& s, const Regs& r) -> void {
    const std::string& state = r.state;
    std::string line = "Output " + std::to_string(s.channel) + ": " + state;
    if (s.waveform && (state == "on" || state == "ready" || state == "changed_elsewhere")) {
        line += ", " + *s.waveform;
        if (s.arb || s.arbFile) {
            line += " " + (s.arb ? *s.arb : *s.arbFile);
        }
        if (s.frequencyHz) {
            line += " " + rp::cli::formatSi(*s.frequencyHz, "Hz");
        }
        if (s.axi.value_or(false)) {
            line += " from the DMA memory";
        }
        if (s.sweepToHz) {
            line += ".." + rp::cli::formatSi(*s.sweepToHz, "Hz");
        }
        if (s.amplitudeVpp) {
            line += " " + rp::cli::formatSi(*s.amplitudeVpp, "Vpp");
        }
        if (s.offsetV && *s.offsetV != 0) {
            line += " offset " + rp::cli::formatSi(*s.offsetV, "V");
        }
        if (s.load) {
            line += " " + *s.load;
        }
        if (s.gain) {
            line += " " + *s.gain;
        }
        if (s.burstCount) {
            line += ", bursts of " + std::to_string(*s.burstCount);
        }
        if (s.trigger && *s.trigger != "internal") {
            line += ", trigger " + *s.trigger;
        }
    }
    if (r.tempAlarm && *r.tempAlarm) {
        line += ", the DAC has overheated";
    }
    if (s.setBy && state != "unknown") {
        line += " (set by " + *s.setBy + ")";
    }
    std::fprintf(f, "%s\n", line.c_str());
}

auto triggerOutName(rp::scope::Hw& api) -> std::string {
    bool on = false;
    rp_outTiggerMode_t mode = OUT_TR_ADC;
    RP_CLI_TRY(api.GetDpinEnableTrigOutput(&on));
    RP_CLI_TRY(api.GetSourceTrigOutput(&mode));
    return !on ? "off" : mode == OUT_TR_DAC ? "dac" : "adc";
}

// A level option (--init-level, --last-level): the output level, within the range of every
// channel; the FPGA adds the offset to the value librp writes, so level - offset is within it too.
auto checkLevel(const board::Context& ctx, const std::vector<int>& channels, double level, double offset, bool load50, const char* option) -> void {
    const std::string name = option == std::string("init_level") ? "--init-level" : "--last-level";
    for (const int ch : channels) {
        const auto r = board::genOffset(ctx, ch, load50);
        if (!r) {
            continue;
        }
        const bool inside = level >= r->min && level <= r->max;
        if (!inside || level - offset < r->min || level - offset > r->max) {
            Json d = Json::object();
            d["option"] = option;
            d["value"] = level;
            d["min"] = r->min;
            d["max"] = r->max;
            fail(Exit::Range,
                 name + " " + rp::cli::formatSi(level, "V") +
                     (inside ? " is too far from the offset " + rp::cli::formatSi(offset, "V") : std::string(" is beyond the output range")) +
                     (load50 ? " into 50 Ohm" : ""),
                 d, inside ? "The generator adds the offset to the level: |level - offset| must be within the output range." : "");
        }
    }
}

// --- set -------------------------------------------------------------------------------------

auto setAction(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    board::requireFeature(ctx, board::Feature::Dac);
    const auto channels = selectedChannels(ctx, v, true);

    // what to generate, checked before anything touches the board
    if (v.has("sync")) {
        paramError("--sync goes with --start", "sync", "rp-generate --start --channel all --sync");
    }
    if (v.has("arb") && v.has("arb_file")) {
        paramError("--arb and --arb-file both give the waveform: give one", "arb_file");
    }
    const bool arbGiven = v.has("arb") || v.has("arb_file");
    std::string wave = v.get<std::string>("wave");
    if (arbGiven && !v.isExplicit("wave")) {
        wave = "arbitrary";
    }
    if (v.has("sweep_to") && !v.isExplicit("wave")) {
        wave = "sweep";
    }
    if (wave == "arbitrary" && !arbGiven) {
        paramError("--wave arbitrary needs --arb NAME (a signal of the ARB manager) or --arb-file PATH", "arb");
    }
    if (arbGiven && wave != "arbitrary") {
        paramError(std::string(v.has("arb") ? "--arb" : "--arb-file") + " goes with --wave arbitrary", v.has("arb") ? "arb" : "arb_file");
    }
    if (wave == "sweep" && !v.has("sweep_to")) {
        paramError("--wave sweep needs --sweep-to (the end frequency)", "sweep_to");
    }
    if (v.has("sweep_to") && wave != "sweep") {
        paramError("--sweep-to goes with --wave sweep", "sweep_to");
    }
    if (v.has("duty") && wave != "pwm") {
        paramError("--duty goes with --wave pwm", "duty");
    }
    const bool axi = v.has("axi");
    if (axi) {
        for (const char* o : {"burst_count", "phase", "sweep_to"}) {
            if (v.has(o)) {
                paramError(std::string("--axi plays the file continuously: --") + (o == std::string("burst_count") ? "burst-count" : o == std::string("phase") ? "phase" : "sweep-to") +
                               " does not go with it",
                           o);
            }
        }
        // librp checks the samples of rp_GenAxiWriteWaveform (-1..1 here) against the output
        // full scale in volts (D20)
        for (const int ch : channels) {
            const auto& fs = ctx.facts().dacOutFullScaleV;
            if (ch - 1 < static_cast<int>(fs.size()) && fs[static_cast<size_t>(ch - 1)] < 1.0) {
                Json d = Json::object();
                d["option"] = "axi";
                fail(Exit::Unsupported, "librp does not take a full-scale waveform from the DMA memory on this model (its outputs are below 1 V)", d);
            }
        }
    }
    const bool dc = wave == "dc" || wave == "dc_neg";
    if (!v.has("freq") && !dc && wave != "noise" && !axi) {
        paramError("--freq is needed for --wave " + wave, "freq");
    }
    if (v.has("freq") && v.get<double>("freq") <= 0) {
        // librp takes 0 and leaves the old frequency in the FPGA (D9)
        Json d = Json::object();
        d["option"] = "freq";
        d["value"] = v.get<double>("freq");
        fail(Exit::Range, "--freq must be above 0 Hz", d, "Use --wave dc with --offset for a level, or stop to turn the output off.");
    }
    if (v.has("arb_file") && v.has("amplitude")) {
        paramError("--arb-file gives the volts: --amplitude does not go with it", "amplitude", "Scale the values of the file.");
    }
    if (!v.has("amplitude") && !v.has("arb_file")) {
        paramError("--amplitude is needed (peak-to-peak, e.g. --amplitude 1 or 500mVpp)", "amplitude");
    }
    if (v.has("hold_last") && v.has("last_level")) {
        paramError("--hold-last and --last-level both give the level after the bursts: give one", "last_level");
    }
    const std::string trigger = v.get<std::string>("trigger");
    if (v.has("debounce") && trigger == "internal") {
        paramError("--debounce is for an external trigger (--trigger ext_pe or ext_ne)", "debounce");
    }
    if (v.has("load")) {
        board::requireFeature(ctx, board::Feature::DacLoad50Ohm);
    }
    if (v.has("gain")) {
        board::requireFeature(ctx, board::Feature::DacGainX5);
    }
    // the temperature protection of the DAC is on the 250-12 models, the ones with the x5 gain
    if (v.has("temp_protection") && !board::hasFeature(ctx, board::Feature::DacGainX5)) {
        Json d = Json::object();
        d["option"] = "temp_protection";
        fail(Exit::Unsupported, "This model has no temperature protection of the DAC (the 250-12 models have it)", d);
    }
    const bool load50 = v.has("load") && v.get<std::string>("load") == "50ohm";

    std::vector<float> arbData;
    std::string arbLabel;
    double vpp = v.has("amplitude") ? v.get<double>("amplitude") : 0.0;
    if (v.has("arb_file")) {
        const std::string path = v.get<std::string>("arb_file");
        // with --axi the memory limits it (checked when the place is chosen)
        const auto shape = normalize(readArbFile(path, axi ? size_t(64) << 20 : kArbMaxSamples));
        arbData = shape.normalized;
        vpp = shape.peakV * 2;
        arbLabel = path;
    }
    const double offset = v.get<double>("offset");
    for (const int ch : channels) {
        board::requireAmplitudeAndOffset(ctx, ch, vpp / 2, offset, load50);
    }
    if (v.has("init_level")) {
        checkLevel(ctx, channels, v.get<double>("init_level"), offset, load50, "init_level");
        if (board::hasFeature(ctx, board::Feature::DacGainX5)) {
            // the register is written, but the output of a 250-12 stays at the offset before
            // the first trigger (D19, seen on a SIGNALlab 250-12)
            Json d = Json::object();
            d["option"] = "init_level";
            out.warn("On the 250-12 the output stays at the offset before the first trigger: --init-level has no effect", d);
        }
    }
    if (v.has("last_level")) {
        checkLevel(ctx, channels, v.get<double>("last_level"), offset, load50, "last_level");
    }
    if (v.has("burst_period") && v.has("freq")) {
        const double burst = static_cast<double>(v.get<uint64_t>("burst_count")) / v.get<double>("freq");
        const double period = v.get<rp::cli::Duration>("burst_period").seconds();
        if (period < burst) {
            Json d = Json::object();
            d["option"] = "burst_period";
            d["value"] = period;
            d["min"] = burst;
            fail(Exit::Range, "--burst-period " + rp::cli::formatSi(period, "s") + " is shorter than the burst (" + rp::cli::formatSi(burst, "s") + ")", d,
                 "The period runs from the start of one burst to the start of the next.");
        }
    }
    if (v.has("arb")) {
        const std::string name = v.get<std::string>("arb");
        const auto list = api.arbNames();
        if (std::find(list.begin(), list.end(), name) == list.end()) {
            Json d = Json::object();
            d["option"] = "arb";
            d["value"] = name;
            Json names = Json::array();
            for (const auto& n : list) {
                names.pushBack(n);
            }
            d["choices"] = names;
            fail(Exit::Param, "No ARB signal '" + name + "'", d, list.empty() ? "Add one in the ARB manager of the web interface." : "");
        }
        if (api.arbSignal(name, arbData) != 0 || arbData.empty()) {
            fail(Exit::Hw, "Cannot read the ARB signal '" + name + "'");
        }
        if (arbData.size() > kArbMaxSamples) {
            fail(Exit::Range, "The ARB signal '" + name + "' has more than " + std::to_string(kArbMaxSamples) + " samples");
        }
        arbLabel = name;
    }

    board::requireFpga(kImage, "rp-generate", &out, api.root());
    holdLock("fast_dac", "rp-generate", out, api.root());
    initApi(api, v.has("debug_registers"), out);
    setCalibration(api, v.get<bool>("calibration"));

    // an error or a signal half way: that output goes off again (and gives its DMA memory back)
    auto done = std::make_shared<std::vector<int>>();
    for (const int ch : channels) {
        out.onCleanup("turn output " + std::to_string(ch) + " off", [&api, ch, done, axi] {
            if (std::find(done->begin(), done->end(), ch) == done->end()) {
                api.GenOutDisable(rpChannel(ch));
                if (axi) {
                    api.GenAxiSetEnable(rpChannel(ch), false);
                }
            }
        });
    }

    // --axi: the place of the waveform in the DMA memory, the decimation for --freq
    std::optional<rp::scope::AxiMemLock> axiLock;
    std::vector<uint32_t> axiAt;
    std::vector<float> axiData;
    uint32_t axiDecimation = 1;
    double axiFreq = 0;
    if (axi) {
        const uint64_t samples = arbData.size();
        // librp reserves multiples of 0x80 bytes: the waveform repeated so that it fills them exactly
        const uint64_t repeat = 64 / std::gcd<uint64_t>(samples, 64);
        const uint64_t bytes = samples * repeat * 2;
        rp::scope::AxiRegion region;
        RP_CLI_TRY(api.GenAxiGetMemoryRegion(&region.start, &region.size));
        if (bytes * channels.size() > region.size) {
            Json d = Json::object();
            d["option"] = "arb_file";
            d["samples"] = samples;
            d["max"] = static_cast<uint64_t>(region.size / 2 / channels.size() / repeat * repeat);
            fail(Exit::Range, "The waveform of " + arbLabel + " (" + std::to_string(samples) + " samples) does not fit into the DMA memory", d);
        }
        axiLock.emplace(api.root());
        auto others = rp::scope::axiInUse(api, api.root(), 0, false);
        others.erase(std::remove_if(others.begin(), others.end(),
                                    [&](const rp::scope::AxiUse& u) { return u.generator && std::find(channels.begin(), channels.end(), u.channel) != channels.end(); }),
                     others.end());
        auto used = others;
        for (const int ch : channels) {
            const auto at = rp::scope::axiPlace(region, used, bytes, rp::scope::kAxiAlign, true);
            if (!at) {
                rp::scope::axiNoRoom(bytes * channels.size(), region, others, "arb_file");
            }
            axiAt.push_back(*at);
            rp::scope::AxiUse mine;
            mine.generator = true;
            mine.channel = ch;
            mine.start = *at;
            mine.end = static_cast<uint32_t>(*at + bytes);
            used.push_back(mine);
        }
        axiData.reserve(samples * repeat);
        for (uint64_t r = 0; r < repeat; ++r) {
            axiData.insert(axiData.end(), arbData.begin(), arbData.end());
        }
        // the FPGA plays one sample per `decimation` DAC clocks
        const double rate = static_cast<double>(ctx.facts().dacRateHz);
        if (v.has("freq")) {
            const double want = v.get<double>("freq");
            const double d = std::round(rate / (static_cast<double>(samples) * want));
            if (d < 1 || d > 65535) {
                Json det = Json::object();
                det["option"] = "freq";
                det["value"] = want;
                det["min"] = rate / (static_cast<double>(samples) * 65535);
                det["max"] = rate / static_cast<double>(samples);
                fail(Exit::Range, "--freq " + rp::cli::formatSi(want, "Hz") + " is beyond what " + std::to_string(samples) + " samples from the DMA memory give (" +
                                      rp::cli::formatSi(rate / (static_cast<double>(samples) * 65535), "Hz") + " .. " + rp::cli::formatSi(rate / static_cast<double>(samples), "Hz") + ")",
                     det);
            }
            axiDecimation = static_cast<uint32_t>(d);
        }
        axiFreq = rate / (static_cast<double>(samples) * axiDecimation);
        if (v.has("freq") && std::fabs(axiFreq - v.get<double>("freq")) > 1e-3 * v.get<double>("freq")) {
            Json d = Json::object();
            d["option"] = "freq";
            d["frequency_hz"] = axiFreq;
            out.warn("The file repeats at " + rp::cli::formatSi(axiFreq, "Hz") + " (decimation " + std::to_string(axiDecimation) + "), the nearest to --freq", d);
        }
    }

    // the settings of both outputs
    std::optional<std::string> triggerOut;
    if (v.has("trigger_out")) {
        const bool dac = v.get<std::string>("trigger_out") == "dac";
        if (dac) {
            RP_CLI_TRY(api.SetSourceTrigOutput(OUT_TR_DAC));
        }
        RP_CLI_TRY(api.SetDpinEnableTrigOutput(dac));
        triggerOut = v.get<std::string>("trigger_out");
    }
    if (v.has("debounce")) {
        RP_CLI_TRY(api.GenSetExtTriggerDebouncerUs(v.get<rp::cli::Duration>("debounce").seconds() * 1e6));
    }

    const bool start = !v.has("no_start");
    std::vector<ChannelState> states;
    for (size_t idx = 0; idx < channels.size(); ++idx) {
        const int ch = channels[idx];
        rp::cli::checkInterrupted();
        ChannelState s;
        s.channel = ch;
        s.waveform = wave;
        rp::scope::OutputConfig o;
        o.channel = ch;
        o.wave = wave;
        o.vpp = vpp;
        o.offset = offset;
        o.load50 = load50;
        o.trigger = trigger;
        if (axi) {
            o.arb = axiData;
            o.axiAt = axiAt[idx];
            o.axiDecimation = axiDecimation;
        } else {
            if (v.has("freq")) {
                o.freq = v.get<double>("freq");
            }
            o.phase = v.getOr<double>("phase", 0.0);
            if (wave == "arbitrary") {
                o.arb = arbData;
            }
        }
        if (wave == "sweep") {
            o.freq = v.get<double>("freq");
            o.sweepTo = v.get<double>("sweep_to");
            o.sweepMode = v.getOr<std::string>("sweep_mode", "log");
            o.sweepDir = v.getOr<std::string>("sweep_dir", "up_down");
        }
        if (wave == "pwm") {
            o.dutyPct = v.getOr<double>("duty", 50.0);
        }
        if (v.has("rise_time")) {
            o.riseS = v.get<rp::cli::Duration>("rise_time").seconds();
        }
        if (v.has("fall_time")) {
            o.fallS = v.get<rp::cli::Duration>("fall_time").seconds();
        }
        if (v.has("init_level")) {
            o.initLevel = v.get<double>("init_level");
        }
        if (v.has("burst_count")) {
            o.burstCount = v.get<uint64_t>("burst_count");
            o.burstRepetitions = v.getOr<uint64_t>("burst_repetitions", 1);
            if (v.has("burst_period")) {
                o.burstPeriodS = v.get<rp::cli::Duration>("burst_period").seconds();
            }
            if (v.has("last_level")) {
                o.lastLevel = v.get<double>("last_level");
            }
            o.holdLast = v.has("hold_last");
        }
        o.gain = v.getOr<std::string>("gain", "x1");
        if (v.has("temp_protection")) {
            o.tempProtection = v.get<std::string>("temp_protection") == "on";
        }
        const auto applied = rp::scope::configureOutput(api, ctx, o);

        // what was set, for the state file and the result
        if (board::hasFeature(ctx, board::Feature::DacLoad50Ohm)) {
            s.load = load50 ? "50ohm" : "hiz";
        }
        s.offsetV = offset;
        s.amplitudeVpp = vpp;
        if (axi) {
            s.frequencyHz = axiFreq;
            s.axi = true;
        } else {
            s.frequencyHz = o.freq;
            s.phaseDeg = o.phase;
        }
        s.trigger = trigger;
        if (v.has("debounce")) {
            s.debounceS = v.get<rp::cli::Duration>("debounce").seconds();
        }
        s.triggerOut = triggerOut;
        if (wave == "sweep") {
            s.sweepToHz = o.sweepTo;
            s.sweepMode = o.sweepMode;
            s.sweepDir = o.sweepDir;
        }
        if (wave == "pwm") {
            s.dutyPct = o.dutyPct;
        }
        if (wave == "arbitrary") {
            if (v.has("arb")) {
                s.arb = arbLabel;
            } else {
                s.arbFile = arbLabel;
            }
        }
        s.riseTimeS = o.riseS;
        s.fallTimeS = o.fallS;
        s.initLevelV = applied.initLevel;
        if (o.burstCount) {
            s.burstCount = o.burstCount;
            s.burstRepetitions = o.burstRepetitions;
            s.burstPeriodS = o.burstPeriodS;
            if (applied.holdLast) {
                s.holdLast = true;
            } else {
                s.lastLevelV = applied.lastLevel;
            }
        }
        if (board::hasFeature(ctx, board::Feature::DacGainX5)) {
            s.gain = o.gain;
        }
        s.tempProtection = o.tempProtection;
        const rp_channel_t c = rpChannel(ch);
        if (start) {
            RP_CLI_TRY(api.GenOutEnable(c));
            if (channels.size() == 1) {
                // restart this channel alone: without a trigger the state machine keeps the old
                // frequency and waveform; rp_GenSynchronise would restart the other output too
                RP_CLI_TRY(api.GenResetTrigger(c));
            }
        }
        s.enabled = start;
        s.ready = !start;
        s.calibration = v.get<bool>("calibration");
        s.setBy = pidTag("rp-generate");
        s.setAt = static_cast<int64_t>(std::time(nullptr));
        states.push_back(s);
        done->push_back(ch);
    }
    if (start && channels.size() > 1) {
        RP_CLI_TRY(api.GenSynchronise());  // restart both outputs, in phase
    }
    const std::string state = start ? "on" : "ready";
    for (size_t i = 0; i < states.size(); ++i) {
        if (!writeState(states[i], api.root())) {
            out.warn("Cannot write /run/redpitaya/rp-generate: rp-generate --status and --start will not know this setting");
        }
        Regs r;
        r.enabled = start;
        r.state = state;
        fill(out, g.set, i, states[i], r);
        if (!out.isJson()) {
            printText(out.text(), states[i], r);
        }
    }
    out.set(g.setTriggerOut, triggerOutName(api));
    return 0;
}

// --- status, stop, start, trigger ------------------------------------------------------------

auto readChannel(const board::Context& ctx, rp::scope::Hw& api, int ch, bool imageOk) -> std::pair<ChannelState, Regs> {
    const auto file = readState(ch, api.root());
    ChannelState s = file.value_or(ChannelState{});
    s.channel = ch;
    Regs r;
    if (!imageOk) {
        r.state = "unknown";
        return {s, r};
    }
    bool on = false;
    RP_CLI_TRY(api.GenOutIsEnabled(rpChannel(ch), &on));
    rp_trig_src_t trig = RP_GEN_TRIG_SRC_INTERNAL;
    RP_CLI_TRY(api.GenGetTriggerSource(rpChannel(ch), &trig));
    r.enabled = on;
    if (!file) {
        r.state = on ? "unknown" : "off";
    } else if (file->ready && !on) {
        r.state = "ready";
    } else if (file->enabled != on || (on && file->trigger && *file->trigger != rp::scope::genTriggerName(trig))) {
        r.state = "changed_elsewhere";
    } else {
        r.state = on ? "on" : "off";
    }
    if (board::hasFeature(ctx, board::Feature::DacGainX5)) {
        bool protection = false;
        bool alarm = false;
        RP_CLI_TRY(api.GetEnableTempProtection(rpChannel(ch), &protection));
        RP_CLI_TRY(api.GetLatchTempAlarm(rpChannel(ch), &alarm));
        r.tempProtection = protection;
        r.tempAlarm = alarm;
    }
    return {s, r};
}

auto report(const board::Context& ctx, rp::cli::Output& out, rp::scope::Hw& api, const ChannelFields& f, const std::vector<int>& channels, bool imageOk) -> void {
    for (size_t i = 0; i < channels.size(); ++i) {
        const auto [s, r] = readChannel(ctx, api, channels[i], imageOk);
        fill(out, f, i, s, r);
        if (!out.isJson()) {
            printText(out.text(), s, r);
        }
    }
}

auto statusAction(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    board::requireFeature(ctx, board::Feature::Dac);
    const auto channels = selectedChannels(ctx, v, false);
    const auto st = board::readFpgaState(api.root());
    const bool imageOk = st.applied && st.base.value_or(st.image.value_or("")) == kImage;
    if (!imageOk) {
        Json d = Json::object();
        d["image"] = st.image ? Json(*st.image) : Json();
        out.warn("The " + std::string(kImage) + " image is not loaded: the outputs can not be read", d);
    } else {
        initApi(api, false, out);
    }
    report(ctx, out, api, g.status, channels, imageOk);
    if (imageOk) {
        out.set(g.statusTriggerOut, triggerOutName(api));
        if (!out.isJson()) {
            std::fprintf(out.text(), "Trigger output (DIO0_N): %s\n", triggerOutName(api).c_str());
        }
    }
    return 0;
}

auto stopAction(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    board::requireFeature(ctx, board::Feature::Dac);
    const auto channels = selectedChannels(ctx, v, false);
    board::requireFpga(kImage, "rp-generate", &out, api.root());
    holdLock("fast_dac", "rp-generate", out, api.root());
    initApi(api, v.has("debug_registers"), out);
    // the offset 0 in volts needs the calibration; without it the output stays a few mV off
    if (api.calibInit() != 0 || api.applyGenCalibration(true) != 0) {
        out.warn("Cannot read the calibration from the EEPROM: the outputs are stopped without it");
    }
    for (const int ch : channels) {
        rp::scope::stopOutput(api, ch);
        auto file = readState(ch, api.root()).value_or(ChannelState{});
        file.channel = ch;
        file.enabled = false;
        file.ready = false;
        file.amplitudeVpp = 0.0;
        file.offsetV = 0.0;
        file.axi.reset();
        file.setBy = pidTag("rp-generate --stop");
        file.setAt = static_cast<int64_t>(std::time(nullptr));
        writeState(file, api.root());
    }
    report(ctx, out, api, g.stop, channels, true);
    return 0;
}

auto startAction(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    board::requireFeature(ctx, board::Feature::Dac);
    const bool all = !v.has("channel") || v.get<std::string>("channel") == "all";
    std::vector<int> channels;
    for (const int ch : selectedChannels(ctx, v, false)) {
        const auto s = readState(ch, api.root());
        const bool set = s && (s->ready || s->enabled);
        if (!set && !all) {
            paramError("Output " + std::to_string(ch) + " is not set", "channel", "Set it first: rp-generate --channel " + std::to_string(ch) + " ... --no-start");
        }
        if (s && (s->ready || (!all && s->enabled))) {
            channels.push_back(ch);
        }
    }
    if (channels.empty()) {
        paramError("No output waits for start", "channel", "Set the outputs with --no-start first.");
    }
    const bool sync = v.has("sync");
    if (sync && channels.size() < 2) {
        paramError("--sync starts two outputs: only output " + std::to_string(channels.front()) + " is set", "sync");
    }
    board::requireFpga(kImage, "rp-generate", &out, api.root());
    holdLock("fast_dac", "rp-generate", out, api.root());
    initApi(api, v.has("debug_registers"), out);
    if (sync) {
        RP_CLI_TRY(api.GenOutEnableSync(true));  // one register write turns both on
        RP_CLI_TRY(api.GenSynchronise());
    } else {
        for (const int ch : channels) {
            RP_CLI_TRY(api.GenOutEnable(rpChannel(ch)));
        }
        if (channels.size() == 1) {
            RP_CLI_TRY(api.GenResetTrigger(rpChannel(channels.front())));
        } else {
            RP_CLI_TRY(api.GenSynchronise());
        }
    }
    for (const int ch : channels) {
        auto s = readState(ch, api.root()).value_or(ChannelState{});
        s.channel = ch;
        s.enabled = true;
        s.ready = false;
        s.setBy = pidTag("rp-generate --start");
        s.setAt = static_cast<int64_t>(std::time(nullptr));
        writeState(s, api.root());
    }
    report(ctx, out, api, g.start, channels, true);
    return 0;
}

auto triggerAction(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    board::requireFeature(ctx, board::Feature::Dac);
    const auto channels = selectedChannels(ctx, v, false);
    board::requireFpga(kImage, "rp-generate", &out, api.root());
    holdLock("fast_dac", "rp-generate", out, api.root());
    initApi(api, v.has("debug_registers"), out);
    for (const int ch : channels) {
        bool on = false;
        RP_CLI_TRY(api.GenOutIsEnabled(rpChannel(ch), &on));
        if (!on) {
            paramError("Output " + std::to_string(ch) + " is off", "channel", "Turn it on first: rp-generate --channel N ... or --start.");
        }
        rp_trig_src_t src = RP_GEN_TRIG_SRC_INTERNAL;
        RP_CLI_TRY(api.GenGetTriggerSource(rpChannel(ch), &src));
        if (src != RP_GEN_TRIG_SRC_INTERNAL) {
            paramError("Output " + std::to_string(ch) + " starts on the external trigger (" + rp::scope::genTriggerName(src) + ")", "channel",
                       "Set it with --trigger internal for a trigger from the program.");
        }
    }
    // the state machine starts over (rp_GenResetTrigger, rp_GenSynchronise for both), also in the
    // middle of bursts; rp_GenTriggerOnly would only write the trigger source again
    if (channels.size() > 1) {
        RP_CLI_TRY(api.GenSynchronise());
    } else {
        RP_CLI_TRY(api.GenResetTrigger(rpChannel(channels.front())));
    }
    report(ctx, out, api, g.trigger, channels, true);
    return 0;
}

}  // namespace

auto run(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    const std::string& action = v.action();
    if (action == "status") {
        return statusAction(g, ctx, v, out, api);
    }
    if (action == "stop") {
        return stopAction(g, ctx, v, out, api);
    }
    if (action == "start") {
        return startAction(g, ctx, v, out, api);
    }
    if (action == "trigger_now") {
        return triggerAction(g, ctx, v, out, api);
    }
    return setAction(g, ctx, v, out, api);
}

}  // namespace gentool
