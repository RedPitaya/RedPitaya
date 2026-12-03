/**
 * @brief One output of the scope tools (rp-generate, rp-measure): everything up to turning it on,
 * in the order librp needs (the workarounds of its defects included), and back to 0 V.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_SCOPE_GEN_CORE_H
#define RP_SCOPE_GEN_CORE_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "hw.h"
#include "rp-cli/board.h"

namespace rp::scope {

// "sine", "square", ..., "arbitrary" -> librp
auto waveformOf(const std::string& name) -> rp_waveform_t;
// "internal", "ext_pe", "ext_ne" -> librp, and back
auto genTriggerOf(const std::string& name) -> rp_trig_src_t;
auto genTriggerName(rp_trig_src_t source) -> const char*;

// librp's RP_NOTS is fine (the model has no such block: an AXI generator, the temperature
// protection); another code is E_HW naming the call.
auto tryOptional(int code, const char* call) -> void;

struct OutputConfig {
    int channel = 1;
    std::string wave = "sine";
    double vpp = 0;     // peak to peak
    double offset = 0;  // V
    std::optional<double> freq;
    double phase = 0;
    std::string trigger = "internal";
    bool load50 = false;               // used where the model sets the load
    std::string gain = "x1";           // used where the model has the x5 gain
    std::optional<double> sweepTo;     // --wave sweep
    std::string sweepMode = "log", sweepDir = "up_down";
    std::optional<double> dutyPct;     // --wave pwm
    std::vector<float> arb;            // --wave arbitrary: -1..1 (the 16384 buffer, or the DMA one)
    std::optional<double> riseS, fallS;
    std::optional<double> initLevel;   // absolute; the offset if not given
    // bursts
    std::optional<uint64_t> burstCount;
    uint64_t burstRepetitions = 1;
    std::optional<double> burstPeriodS;
    std::optional<double> lastLevel;   // absolute; the offset if not given
    bool holdLast = false;
    // the DMA memory (--axi): the waveform `arb` from `axiAt`, one sample per `axiDecimation` clocks
    std::optional<uint32_t> axiAt;
    uint32_t axiDecimation = 1;
    std::optional<bool> tempProtection;
};

struct OutputApplied {
    double initLevel = 0;
    std::optional<double> lastLevel;  // null with hold-last
    bool holdLast = false;
};

// The output set and left off (rp_GenOutDisable): the caller turns it on and restarts it.
auto configureOutput(Hw& api, const rp::cli::board::Context& ctx, const OutputConfig& c) -> OutputApplied;

// Amplitude and offset 0 (a disabled output keeps its offset: D1), off, the AXI mode off.
auto stopOutput(Hw& api, int channel) -> void;

}  // namespace rp::scope

#endif  // RP_SCOPE_GEN_CORE_H
