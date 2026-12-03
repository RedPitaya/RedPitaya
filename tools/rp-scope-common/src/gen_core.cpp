/**
 * @brief One output of the scope tools (see gen_core.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_core.h"

#include "acq_core.h"
#include "rp-cli/error.h"
#include "rp-cli/rp_codes.h"

namespace rp::scope {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;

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

auto genTriggerOf(const std::string& t) -> rp_trig_src_t {
    if (t == "ext_pe") {
        return RP_GEN_TRIG_SRC_EXT_PE;
    }
    if (t == "ext_ne") {
        return RP_GEN_TRIG_SRC_EXT_NE;
    }
    return RP_GEN_TRIG_SRC_INTERNAL;
}

auto genTriggerName(rp_trig_src_t t) -> const char* {
    switch (t) {
        case RP_GEN_TRIG_SRC_EXT_PE:
            return "ext_pe";
        case RP_GEN_TRIG_SRC_EXT_NE:
            return "ext_ne";
        default:
            return "internal";
    }
}

auto tryOptional(int code, const char* call) -> void {
    if (code != RP_OK && code != RP_NOTS) {
        Json d = Json::object();
        d["call"] = call;
        d["rp_code"] = code;
        fail(Exit::Hw, std::string("librp failed: ") + call, d);
    }
}

auto configureOutput(Hw& api, const board::Context& ctx, const OutputConfig& o) -> OutputApplied {
    OutputApplied r;
    const rp_channel_t c = rpChannel(o.channel);
    const bool axi = o.axiAt.has_value();
    // the signal comes from the buffer of the channel, not from the DMA memory a program with
    // rp_GenAxi* left on (G8)
    tryOptional(api.GenAxiSetEnable(c, false), "rp_GenAxiSetEnable(false)");
    if (board::hasFeature(ctx, board::Feature::DacLoad50Ohm)) {
        RP_CLI_TRY(api.GenSetLoadMode(c, o.load50 ? RP_GEN_50Ohm : RP_GEN_HI_Z));
    }
    RP_CLI_TRY(api.GenOutDisable(c));
    // librp checks the offset against the amplitude it has (and the amplitude against the
    // offset): amplitude 0 first, so that any valid pair is taken (D2)
    RP_CLI_TRY(api.GenAmp(c, 0));
    RP_CLI_TRY(api.GenOffset(c, static_cast<float>(o.offset)));
    RP_CLI_TRY(api.GenAmp(c, static_cast<float>(o.vpp / 2)));
    if (axi) {
        std::vector<float> data = o.arb;
        RP_CLI_TRY(api.GenAxiReserveMemory(c, *o.axiAt, static_cast<uint32_t>(*o.axiAt + data.size() * 2)));
        RP_CLI_TRY(api.GenAxiSetDecimationFactor(c, o.axiDecimation));
        RP_CLI_TRY(api.GenAxiWriteWaveform(c, data.data(), static_cast<int>(data.size())));
    } else {
        if (o.freq) {
            RP_CLI_TRY(api.GenFreq(c, static_cast<float>(*o.freq)));
        }
        RP_CLI_TRY(api.GenPhase(c, static_cast<float>(o.phase)));
    }
    RP_CLI_TRY(api.GenTriggerSource(c, genTriggerOf(o.trigger)));
    if (o.wave == "sweep") {
        RP_CLI_TRY(api.GenSweepStartFreq(c, static_cast<float>(o.freq.value_or(0))));
        RP_CLI_TRY(api.GenSweepEndFreq(c, static_cast<float>(o.sweepTo.value_or(0))));
        RP_CLI_TRY(api.GenSweepMode(c, o.sweepMode == "linear" ? RP_GEN_SWEEP_MODE_LINEAR : RP_GEN_SWEEP_MODE_LOG));
        RP_CLI_TRY(api.GenSweepDir(c, o.sweepDir == "normal" ? RP_GEN_SWEEP_DIR_NORMAL : RP_GEN_SWEEP_DIR_UP_DOWN));
    }
    if (o.wave == "pwm") {
        RP_CLI_TRY(api.GenDutyCycle(c, static_cast<float>(o.dutyPct.value_or(50.0) / 100.0)));  // librp takes a fraction (D6)
    }
    if (o.wave == "arbitrary" && !axi) {
        std::vector<float> data = o.arb;
        RP_CLI_TRY(api.GenArbWaveform(c, data.data(), static_cast<int>(data.size())));
    }
    if (!axi) {
        RP_CLI_TRY(api.GenWaveform(c, waveformOf(o.wave)));
    }
    if (o.riseS) {
        RP_CLI_TRY(api.GenRiseTime(c, static_cast<float>(*o.riseS * 1e6)));
    }
    if (o.fallS) {
        RP_CLI_TRY(api.GenFallTime(c, static_cast<float>(*o.fallS * 1e6)));
    }
    // the level before the first trigger: the offset unless given, not what the last program
    // left; the FPGA adds the offset to the value
    r.initLevel = o.initLevel.value_or(o.offset);
    RP_CLI_TRY(api.GenSetInitGenValue(c, static_cast<float>(r.initLevel - o.offset)));
    if (o.burstCount) {
        RP_CLI_TRY(api.GenMode(c, RP_GEN_MODE_BURST));
        RP_CLI_TRY(api.GenBurstCount(c, static_cast<int>(*o.burstCount)));
        RP_CLI_TRY(api.GenBurstRepetitions(c, static_cast<int>(o.burstRepetitions)));
        if (o.burstPeriodS) {
            RP_CLI_TRY(api.GenBurstPeriodD(c, *o.burstPeriodS * 1e6));  // microseconds, not rounded
        }
        // the level after the bursts, the offset unless given (the FPGA adds the offset)
        double last = o.lastLevel.value_or(o.offset);
        bool hold = o.holdLast;
        if (hold && o.wave == "arbitrary" && !o.arb.empty()) {
            // librp holds sample 16383 of its buffer, beyond a shorter waveform (D18): the
            // level of the last sample of the waveform is given instead
            last = o.vpp / 2 * static_cast<double>(o.arb.back()) + o.offset;
            hold = false;
            r.holdLast = true;
        }
        RP_CLI_TRY(api.GenBurstLastValue(c, static_cast<float>(last - o.offset)));
        // after the waveform: librp reads the last sample of the buffer it has (D5)
        RP_CLI_TRY(api.GenSetUseLastSample(c, hold));
        if (hold) {
            r.holdLast = true;
        } else if (!r.holdLast) {
            r.lastLevel = last;
        }
    } else {
        RP_CLI_TRY(api.GenMode(c, RP_GEN_MODE_CONTINUOUS));  // also when the last one left bursts
    }
    if (board::hasFeature(ctx, board::Feature::DacGainX5)) {
        RP_CLI_TRY(api.GenSetGainOut(c, o.gain == "x5" ? RP_GAIN_5X : RP_GAIN_1X));
    }
    if (o.tempProtection) {
        RP_CLI_TRY(api.SetEnableTempProtection(c, *o.tempProtection));
    }
    if (axi) {
        RP_CLI_TRY(api.GenAxiSetEnable(c, true));  // the registers show the memory taken now
    }
    return r;
}

auto stopOutput(Hw& api, int channel) -> void {
    const rp_channel_t c = rpChannel(channel);
    // a disabled output keeps its offset (D1): amplitude and offset 0 first
    RP_CLI_TRY(api.GenAmp(c, 0));
    RP_CLI_TRY(api.GenOffset(c, 0));
    RP_CLI_TRY(api.GenOutDisable(c));
    // the DMA memory of --axi is free again (the registers say who uses it)
    tryOptional(api.GenAxiSetEnable(c, false), "rp_GenAxiSetEnable(false)");
}

}  // namespace rp::scope
