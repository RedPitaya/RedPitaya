/**
 * @brief The actions of the named form of generate: set, status, stop.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_body.h"

#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <memory>
#include <vector>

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

namespace {

constexpr const char* kImage = "v0.94";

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

auto rpChannel(int ch) -> rp_channel_t {
    return static_cast<rp_channel_t>(ch - 1);
}

auto waveformOf(const std::string& w) -> rp_waveform_t {
    if (w == "square") {
        return RP_WAVEFORM_SQUARE;
    }
    if (w == "triangle") {
        return RP_WAVEFORM_TRIANGLE;
    }
    if (w == "ramp_up") {
        return RP_WAVEFORM_RAMP_UP;
    }
    if (w == "ramp_down") {
        return RP_WAVEFORM_RAMP_DOWN;
    }
    if (w == "dc") {
        return RP_WAVEFORM_DC;
    }
    if (w == "dc_neg") {
        return RP_WAVEFORM_DC_NEG;
    }
    if (w == "pwm") {
        return RP_WAVEFORM_PWM;
    }
    if (w == "sweep") {
        return RP_WAVEFORM_SWEEP;
    }
    if (w == "noise") {
        return RP_WAVEFORM_NOISE;
    }
    if (w == "arbitrary") {
        return RP_WAVEFORM_ARBITRARY;
    }
    return RP_WAVEFORM_SINE;
}

auto triggerOf(const std::string& t) -> rp_trig_src_t {
    if (t == "ext_pe") {
        return RP_GEN_TRIG_SRC_EXT_PE;
    }
    if (t == "ext_ne") {
        return RP_GEN_TRIG_SRC_EXT_NE;
    }
    return RP_GEN_TRIG_SRC_INTERNAL;
}

auto triggerName(rp_trig_src_t t) -> const char* {
    switch (t) {
        case RP_GEN_TRIG_SRC_EXT_PE:
            return "ext_pe";
        case RP_GEN_TRIG_SRC_EXT_NE:
            return "ext_ne";
        default:
            return "internal";
    }
}

auto paramError(const std::string& message, const char* option) -> void {
    Json d = Json::object();
    d["option"] = option;
    fail(Exit::Param, message, d);
}

// The lock of the subsystem is held until the end of the cleanup of run(): another tool must not
// start on the hardware while this one still puts it back (stops the acquisition, turns an
// output off). Taken before librp is initialized, so it is released after librp.
auto holdLock(const char* subsystem, const char* tool, rp::cli::Output& out, const std::string& root) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take(subsystem, tool, root));
    out.onCleanup(std::string("release the ") + subsystem + " lock", [lock]() mutable { lock.reset(); });
}

// librp maps the FPGA registers. It is released as the last cleanup action of run(), after the
// others (stop the acquisition, turn an output off) that still need the registers: a release in a
// destructor would come first, when the body ends, and leave them without effect.
auto initApi(rp::scope::Hw& api, bool debug, rp::cli::Output& out) -> void {
    RP_CLI_TRY(api.init(debug));
    out.onCleanup("release librp", [&api] { api.release(); });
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

auto fill(rp::cli::Output& out, const ChannelFields& f, size_t i, const ChannelState& s, std::optional<bool> enabled, const std::string& state) -> void {
    const auto str = [](const std::optional<std::string>& v) { return v ? Json(*v) : Json(); };
    const auto num = [](const std::optional<double>& v) { return v ? Json(*v) : Json(); };
    out.set(f.channel, {i}, static_cast<uint64_t>(s.channel));
    out.set(f.enabled, {i}, enabled ? Json(*enabled) : Json());
    out.set(f.state, {i}, state);
    out.set(f.waveform, {i}, str(s.waveform));
    out.set(f.arb, {i}, str(s.arb));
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
    out.set(f.calibration, {i}, s.calibration ? Json(*s.calibration) : Json());
    out.set(f.setBy, {i}, str(s.setBy));
    out.set(f.setAt, {i}, s.setAt ? Json(*s.setAt) : Json());
}

auto printText(std::FILE* f, const ChannelState& s, const std::string& state) -> void {
    std::string line = "Output " + std::to_string(s.channel) + ": " + state;
    if (s.waveform && (state == "on" || state == "changed_elsewhere")) {
        line += ", " + *s.waveform + (s.arb ? " " + *s.arb : std::string());
        if (s.frequencyHz) {
            line += " " + rp::cli::formatSi(*s.frequencyHz, "Hz");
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
    if (s.setBy && state != "unknown") {
        line += " (set by " + *s.setBy + ")";
    }
    std::fprintf(f, "%s\n", line.c_str());
}

// --- set -------------------------------------------------------------------------------------

auto setAction(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    board::requireFeature(ctx, board::Feature::Dac);
    const auto channels = selectedChannels(ctx, v, true);

    // what to generate, checked before anything touches the board
    std::string wave = v.get<std::string>("wave");
    if (v.has("arb") && !v.isExplicit("wave")) {
        wave = "arbitrary";
    }
    if (v.has("sweep_to") && !v.isExplicit("wave")) {
        wave = "sweep";
    }
    if (wave == "arbitrary" && !v.has("arb")) {
        paramError("--wave arbitrary needs --arb NAME (a signal of the ARB manager)", "arb");
    }
    if (v.has("arb") && wave != "arbitrary") {
        paramError("--arb goes with --wave arbitrary", "arb");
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
    const bool dc = wave == "dc" || wave == "dc_neg";
    if (!v.has("freq") && !dc && wave != "noise") {
        paramError("--freq is needed for --wave " + wave, "freq");
    }
    if (!v.has("amplitude")) {
        paramError("--amplitude is needed (peak-to-peak, e.g. --amplitude 1 or 500mVpp)", "amplitude");
    }
    if (v.has("load")) {
        board::requireFeature(ctx, board::Feature::DacLoad50Ohm);
    }
    if (v.has("gain")) {
        board::requireFeature(ctx, board::Feature::DacGainX5);
    }
    const double vpp = v.get<double>("amplitude");
    const double offset = v.get<double>("offset");
    const bool load50 = v.has("load") && v.get<std::string>("load") == "50ohm";
    for (const int ch : channels) {
        board::requireAmplitudeAndOffset(ctx, ch, vpp / 2, offset, load50);
    }
    std::vector<float> arbData;
    if (wave == "arbitrary") {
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
    }

    board::requireFpga(kImage, "rp-generate", &out, api.root());
    holdLock("fast_dac", "rp-generate", out, api.root());
    initApi(api, v.has("debug_registers"), out);
    setCalibration(api, v.get<bool>("calibration"));

    // an error or a signal half way: that output goes off again
    auto done = std::make_shared<std::vector<int>>();
    for (const int ch : channels) {
        out.onCleanup("turn output " + std::to_string(ch) + " off", [&api, ch, done] {
            if (std::find(done->begin(), done->end(), ch) == done->end()) {
                api.GenOutDisable(rpChannel(ch));
            }
        });
    }

    std::vector<ChannelState> states;
    for (const int ch : channels) {
        rp::cli::checkInterrupted();
        const rp_channel_t c = rpChannel(ch);
        ChannelState s;
        s.channel = ch;
        s.waveform = wave;
        if (board::hasFeature(ctx, board::Feature::DacLoad50Ohm)) {
            RP_CLI_TRY(api.GenSetLoadMode(c, load50 ? RP_GEN_50Ohm : RP_GEN_HI_Z));
            s.load = load50 ? "50ohm" : "hiz";
        }
        RP_CLI_TRY(api.GenOutDisable(c));
        RP_CLI_TRY(api.GenOffset(c, static_cast<float>(offset)));
        s.offsetV = offset;
        RP_CLI_TRY(api.GenAmp(c, static_cast<float>(vpp / 2)));
        s.amplitudeVpp = vpp;
        if (v.has("freq")) {
            RP_CLI_TRY(api.GenFreq(c, static_cast<float>(v.get<double>("freq"))));
            s.frequencyHz = v.get<double>("freq");
        }
        const double phase = v.getOr<double>("phase", 0.0);
        RP_CLI_TRY(api.GenPhase(c, static_cast<float>(phase)));
        s.phaseDeg = phase;
        const std::string trigger = v.get<std::string>("trigger");
        RP_CLI_TRY(api.GenTriggerSource(c, triggerOf(trigger)));
        s.trigger = trigger;
        if (wave == "sweep") {
            RP_CLI_TRY(api.GenSweepStartFreq(c, static_cast<float>(v.get<double>("freq"))));
            RP_CLI_TRY(api.GenSweepEndFreq(c, static_cast<float>(v.get<double>("sweep_to"))));
            const std::string mode = v.getOr<std::string>("sweep_mode", "log");
            const std::string dir = v.getOr<std::string>("sweep_dir", "up_down");
            RP_CLI_TRY(api.GenSweepMode(c, mode == "linear" ? RP_GEN_SWEEP_MODE_LINEAR : RP_GEN_SWEEP_MODE_LOG));
            RP_CLI_TRY(api.GenSweepDir(c, dir == "normal" ? RP_GEN_SWEEP_DIR_NORMAL : RP_GEN_SWEEP_DIR_UP_DOWN));
            s.sweepToHz = v.get<double>("sweep_to");
            s.sweepMode = mode;
            s.sweepDir = dir;
        }
        if (wave == "pwm") {
            const double duty = v.getOr<double>("duty", 50.0);
            RP_CLI_TRY(api.GenDutyCycle(c, static_cast<float>(duty / 100.0)));
            s.dutyPct = duty;
        }
        if (wave == "arbitrary") {
            RP_CLI_TRY(api.GenArbWaveform(c, arbData.data(), static_cast<int>(arbData.size())));
            s.arb = v.get<std::string>("arb");
        }
        RP_CLI_TRY(api.GenWaveform(c, waveformOf(wave)));
        if (v.has("rise_time")) {
            RP_CLI_TRY(api.GenRiseTime(c, static_cast<float>(v.get<rp::cli::Duration>("rise_time").seconds() * 1e6)));
            s.riseTimeS = v.get<rp::cli::Duration>("rise_time").seconds();
        }
        if (v.has("fall_time")) {
            RP_CLI_TRY(api.GenFallTime(c, static_cast<float>(v.get<rp::cli::Duration>("fall_time").seconds() * 1e6)));
            s.fallTimeS = v.get<rp::cli::Duration>("fall_time").seconds();
        }
        if (v.has("burst_count")) {
            RP_CLI_TRY(api.GenMode(c, RP_GEN_MODE_BURST));
            RP_CLI_TRY(api.GenBurstCount(c, static_cast<int>(v.get<uint64_t>("burst_count"))));
            const auto reps = v.getOr<uint64_t>("burst_repetitions", 1);
            RP_CLI_TRY(api.GenBurstRepetitions(c, static_cast<int>(reps)));
            s.burstCount = v.get<uint64_t>("burst_count");
            s.burstRepetitions = reps;
            if (v.has("burst_period")) {
                const double sec = v.get<rp::cli::Duration>("burst_period").seconds();
                RP_CLI_TRY(api.GenBurstPeriod(c, static_cast<float>(sec * 1e6)));
                s.burstPeriodS = sec;
            }
        } else {
            RP_CLI_TRY(api.GenMode(c, RP_GEN_MODE_CONTINUOUS));  // also when the last one left bursts
        }
        if (board::hasFeature(ctx, board::Feature::DacGainX5)) {
            const std::string gain = v.getOr<std::string>("gain", "x1");
            RP_CLI_TRY(api.GenSetGainOut(c, gain == "x5" ? RP_GAIN_5X : RP_GAIN_1X));
            s.gain = gain;
        }
        RP_CLI_TRY(api.GenOutEnable(c));
        if (channels.size() == 1) {
            // restart this channel alone: without a trigger the state machine keeps the old
            // frequency and waveform; rp_GenSynchronise would restart the other output too
            RP_CLI_TRY(api.GenResetTrigger(c));
        }
        s.enabled = true;
        s.calibration = v.get<bool>("calibration");
        s.setBy = "rp-generate (pid " + std::to_string(::getpid()) + ")";
        s.setAt = static_cast<int64_t>(std::time(nullptr));
        states.push_back(s);
        done->push_back(ch);
    }
    if (channels.size() > 1) {
        RP_CLI_TRY(api.GenSynchronise());  // restart both outputs, in phase
    }
    for (size_t i = 0; i < states.size(); ++i) {
        if (!writeState(states[i], api.root())) {
            out.warn("Cannot write /run/redpitaya/rp-generate: rp-generate --status will not know this setting");
        }
        fill(out, g.set, i, states[i], true, "on");
        if (!out.isJson()) {
            printText(out.text(), states[i], "on");
        }
    }
    return 0;
}

// --- status, stop ----------------------------------------------------------------------------

auto readChannel(rp::scope::Hw& api, int ch, bool imageOk) -> std::pair<ChannelState, std::pair<std::optional<bool>, std::string>> {
    const auto file = readState(ch, api.root());
    ChannelState s = file.value_or(ChannelState{});
    s.channel = ch;
    if (!imageOk) {
        return {s, {std::nullopt, "unknown"}};
    }
    bool on = false;
    RP_CLI_TRY(api.GenOutIsEnabled(rpChannel(ch), &on));
    rp_trig_src_t trig = RP_GEN_TRIG_SRC_INTERNAL;
    RP_CLI_TRY(api.GenGetTriggerSource(rpChannel(ch), &trig));
    std::string state;
    if (!file) {
        state = on ? "unknown" : "off";
    } else if (file->enabled != on || (on && file->trigger && *file->trigger != triggerName(trig))) {
        state = "changed_elsewhere";
    } else {
        state = on ? "on" : "off";
    }
    return {s, {on, state}};
}

auto statusAction(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api, bool stop) -> int {
    board::requireFeature(ctx, board::Feature::Dac);
    const auto channels = selectedChannels(ctx, v, false);
    bool imageOk = true;
    if (stop) {
        board::requireFpga(kImage, "rp-generate", &out, api.root());
        holdLock("fast_dac", "rp-generate", out, api.root());
    } else {
        const auto st = board::readFpgaState(api.root());
        imageOk = st.applied && st.base.value_or(st.image.value_or("")) == kImage;
        if (!imageOk) {
            Json d = Json::object();
            d["image"] = st.image ? Json(*st.image) : Json();
            out.warn("The " + std::string(kImage) + " image is not loaded: the outputs can not be read", d);
        }
    }
    if (imageOk) {
        initApi(api, false, out);
    }
    const ChannelFields& f = stop ? g.stop : g.status;
    for (size_t i = 0; i < channels.size(); ++i) {
        const int ch = channels[i];
        if (stop) {
            RP_CLI_TRY(api.GenOutDisable(rpChannel(ch)));
            auto file = readState(ch, api.root()).value_or(ChannelState{});
            file.channel = ch;
            file.enabled = false;
            file.setBy = "rp-generate --stop (pid " + std::to_string(::getpid()) + ")";
            file.setAt = static_cast<int64_t>(std::time(nullptr));
            writeState(file, api.root());
        }
        const auto [s, reg] = readChannel(api, ch, imageOk);
        fill(out, f, i, s, reg.first, reg.second);
        if (!out.isJson()) {
            printText(out.text(), s, reg.second);
        }
    }
    return 0;
}

}  // namespace

auto run(const Generate& g, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    const std::string& action = v.action();
    if (action == "status") {
        return statusAction(g, ctx, v, out, api, false);
    }
    if (action == "stop") {
        return statusAction(g, ctx, v, out, api, true);
    }
    return setAction(g, ctx, v, out, api);
}

}  // namespace gentool
