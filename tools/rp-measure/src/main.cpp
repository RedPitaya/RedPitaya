/**
 * @brief rp-measure: stimulus -> response on the fast DAC and ADC (rp-cli).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "hw.h"
#include "meas_body.h"
#include "meas_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    const auto ctx = rp::cli::board::Context::fromBoard();
    const meastool::Measure m = meastool::makeMeasure(ctx);
    return rp::cli::run(m.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return meastool::run(m, ctx, values, out, rp::scope::boardHw()); });
}
