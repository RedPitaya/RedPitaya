/**
 * @brief rp-spectrum: the spectrum of the fast ADC inputs (rp-cli). The old spectrum is a separate tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "hw.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"
#include "spectrum_body.h"
#include "spectrum_spec.h"

int main(int argc, char* argv[]) {
    const auto ctx = rp::cli::board::Context::fromBoard();
    const spectool::Spectrum s = spectool::makeSpectrum(ctx);
    return rp::cli::run(s.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return spectool::run(s, ctx, values, out, rp::scope::boardHw()); });
}
