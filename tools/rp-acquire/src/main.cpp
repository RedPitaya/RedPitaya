/**
 * @brief rp-acquire: the fast ADC inputs (rp-cli). The old acquire and acquire_p are separate tools.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "acq_body.h"
#include "acq_spec.h"
#include "hw.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    const auto ctx = rp::cli::board::Context::fromBoard();
    const acqtool::Acquire a = acqtool::makeAcquire(ctx);
    return rp::cli::run(a.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return acqtool::run(a, ctx, values, out, rp::scope::boardHw()); });
}
