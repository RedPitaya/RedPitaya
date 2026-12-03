/**
 * @brief The option table of rp-measure: stimulus -> response.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef MEAS_SPEC_H
#define MEAS_SPEC_H

#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/files.h"
#include "rp-cli/spec.h"
#include "rp-cli/stats.h"

namespace meastool {

using rp::cli::FieldRef;

struct Measure {
    rp::cli::ToolSpec spec;
    rp::cli::files::OutputDecl out;
    // stimulus.*
    FieldRef channel, waveform, frequencyHz, amplitudeVpp, offsetV, phaseDeg, burstCount, kept;
    // capture.*
    FieldRef samples, decimation, rateHz, preTrigger, windowPeriods, windowS, reference;
    // inputs[].*
    FieldRef input, range, coupling, amplitudeV, phase, gain, gainDb, phaseShiftDeg, delayS;
    rp::cli::stats::Fields stats;
};

// The waveforms rp-measure generates (periodic ones).
auto measureWaveforms() -> const std::vector<std::string>&;

auto makeMeasure(const rp::cli::board::Context& ctx) -> Measure;

}  // namespace meastool

#endif  // MEAS_SPEC_H
