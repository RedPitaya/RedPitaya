/**
 * @brief acquire: the fast ADC inputs. The named form on rp-cli; the old forms (short options,
 * SIZE DEC, the old long options) by the old code, unchanged (legacy.cpp).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "acq_body.h"
#include "acq_spec.h"
#include "legacy.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    if (!acqtool::isNamedForm(argc, argv)) {
        return legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const acqtool::Acquire a = acqtool::makeAcquire(ctx);
    return rp::cli::run(a.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return acqtool::run(a, ctx, values, out); });
}
