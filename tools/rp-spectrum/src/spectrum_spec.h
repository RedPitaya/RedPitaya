/**
 * @brief The option table of rp-spectrum.
 *
 * Needs no librp and no rp-dsp: the golden files are made from it on the build host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef SPECTRUM_SPEC_H
#define SPECTRUM_SPEC_H

#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/files.h"
#include "rp-cli/spec.h"

namespace spectool {

using rp::cli::FieldRef;

struct Fields {
    // the measurement as a whole
    FieldRef window, minHz, maxHz, decimation, rateHz, resolutionHz, firstHz, points, count, averages;
    // channels[]: over all captures
    FieldRef channel, peakFrequencyHz, peakDbm, peakV, noiseFloorDbm;
    // measurements[]: one per --count, from its last capture (the lines "chN peak:" of the text)
    FieldRef mIndex, mChannel, mPeakFrequencyHz, mPeakDbm;
};

struct Spectrum {
    rp::cli::ToolSpec spec;
    rp::cli::files::OutputDecl out;
    Fields f;
};

auto makeSpectrum(const rp::cli::board::Context& ctx) -> Spectrum;

// The window functions of rp-dsp in the order of rp_dsp_api::window_mode_t.
auto windowNames() -> const std::vector<std::string>&;


}  // namespace spectool

#endif  // SPECTRUM_SPEC_H
