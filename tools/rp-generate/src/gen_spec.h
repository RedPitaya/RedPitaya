/**
 * @brief The option table of rp-generate; no librp, so the golden files are made on the build host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef GEN_SPEC_H
#define GEN_SPEC_H

#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/spec.h"

namespace gentool {

using rp::cli::FieldRef;

// The fields of one channel in the result of every action: channels[].<name>.
struct ChannelFields {
    FieldRef channel, enabled, state, waveform, arb, frequencyHz, sweepToHz, sweepMode, sweepDir;
    FieldRef amplitudeVpp, offsetV, phaseDeg, dutyPct, riseTimeS, fallTimeS, load, gain, trigger;
    FieldRef burstCount, burstRepetitions, burstPeriodS, initLevelV, lastLevelV, holdLast, debounceS, tempProtection;
    FieldRef tempAlarm, axi, calibration, setBy, setAt;
};

struct Generate {
    rp::cli::ToolSpec spec;
    ChannelFields set, status, stop, start, trigger;
    FieldRef setTriggerOut, statusTriggerOut;  // trigger_out: what DIO0_N gives
};

// The most samples of --arb-file (the buffer of a DAC channel).
constexpr size_t kArbMaxSamples = 16384;

// The waveforms of --wave; "arbitrary" needs --arb NAME (a signal of the ARB manager) or --arb-file.
auto waveforms() -> const std::vector<std::string>&;

auto makeGenerate(const rp::cli::board::Context& ctx) -> Generate;

}  // namespace gentool

#endif  // GEN_SPEC_H
