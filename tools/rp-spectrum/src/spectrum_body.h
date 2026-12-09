/**
 * @brief The named form of spectrum: librp through rp::scope::Hw, the FFT of rp-dsp.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef SPECTRUM_BODY_H
#define SPECTRUM_BODY_H

#include "hw.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"
#include "spectrum_spec.h"

namespace spectool {

// The decimation of the old tool for the highest frequency: 16 periods of it in a capture, 1, 2,
// 4, 8 or 16 and above as computed (float arithmetic as there); at most 65536.
auto decimationFor(uint32_t adcRateHz, float maxHz) -> uint32_t;

// The board through `api` (rp::scope::boardHw() on the board, a FakeHw in the unit tests).
auto run(const Spectrum& s, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, rp::scope::Hw& api) -> int;

}  // namespace spectool

#endif  // SPECTRUM_BODY_H
