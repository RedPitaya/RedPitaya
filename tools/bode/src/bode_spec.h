/**
 * @brief The option table of the named form of bode (rp-cli). Needs no librp: the golden files of
 * --describe are made from it on the build host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef BODE_SPEC_H
#define BODE_SPEC_H

#include <optional>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/files.h"
#include "rp-cli/spec.h"

namespace bodetool {

using rp::cli::FieldRef;

// Periods of the stimulus in one capture: fixed in the old tool, the same here.
inline constexpr int kPeriods = 8;

struct Bode {
    rp::cli::ToolSpec spec;
    rp::cli::files::OutputDecl out;
    // stimulus.*
    FieldRef channel, amplitudeV, offsetV;
    // sweep.*
    FieldRef startHz, stopHz, steps, scale, averaging, probe, periods, calibration, skipped;
    // points[].*
    FieldRef frequencyHz, gainDb, phaseDeg;
};

// The named form: an argument that starts with "--". Everything else (the positional form,
// "-calib", "-h", no arguments) is the old tool, run by the old code unchanged.
auto isNamedForm(int argc, char** argv) -> bool;

// The frequency range of the sweep on this model: from the least frequency whose 8 periods fit into
// the buffer at the largest decimation (and the least the applications offer) up to half the ADC
// rate (the limit of the old tool). nullopt: the model is not known or has no outputs.
auto sweepRange(const rp::cli::board::Context& ctx) -> std::optional<rp::cli::Range>;

// The frequencies of the sweep, computed as the old tool does (float, the same rounding).
auto sweepFrequencies(double start, double stop, unsigned steps, bool log) -> std::vector<float>;

auto makeBode(const rp::cli::board::Context& ctx) -> Bode;

}  // namespace bodetool

#endif  // BODE_SPEC_H
