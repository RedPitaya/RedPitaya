/**
 * @brief lcr: the LCR meter with the LCR extension module. The named form on rp-cli; the
 * positional form of the old tool by the old code, unchanged (lcr.cpp, legacyMain).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "legacy.h"
#include "lcr_body.h"
#include "lcr_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    if (!lcrtool::isNamedForm(argc, argv)) {
        return legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const lcrtool::Lcr l = lcrtool::makeLcr(ctx);
    return rp::cli::run(l.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return lcrtool::run(l, ctx, values, out, lcrtool::boardHw()); });
}
