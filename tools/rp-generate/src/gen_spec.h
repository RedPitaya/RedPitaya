/**
 * @brief The option table of generate (named form); no librp, so the golden files are made on
 * the build host. The positional form of the old generate runs the old code (legacy.cpp).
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
    FieldRef burstCount, burstRepetitions, burstPeriodS, calibration, setBy, setAt;
};

struct Generate {
    rp::cli::ToolSpec spec;
    ChannelFields set, status, stop;
};

// The waveforms of --wave; "arbitrary" needs --arb NAME (a signal of the ARB manager).
auto waveforms() -> const std::vector<std::string>&;

auto makeGenerate(const rp::cli::board::Context& ctx) -> Generate;

// The named form runs on rp-cli: any argument that starts with "--", or a short option first
// ("-c 1 -f 1k"). Everything else - the positional form of the old tool (generate 1 0.35 25678901
// sine), "generate -h", no arguments - runs the old code unchanged: the production scripts depend
// on its output and exit codes.
auto isNamedForm(int argc, char** argv) -> bool;

}  // namespace gentool

#endif  // GEN_SPEC_H
