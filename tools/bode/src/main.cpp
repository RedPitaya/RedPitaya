/**
 * @brief bode: the Bode analyzer. The named form on rp-cli; the positional form of the old tool by
 * the old code, unchanged (bode.cpp, legacyMain).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "bode_body.h"
#include "bode_spec.h"
#include "legacy.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    if (!bodetool::isNamedForm(argc, argv)) {
        return legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const bodetool::Bode b = bodetool::makeBode(ctx);
    return rp::cli::run(b.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return bodetool::run(b, ctx, values, out, bodetool::boardHw()); });
}
