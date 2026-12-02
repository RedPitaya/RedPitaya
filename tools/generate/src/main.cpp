/**
 * @brief generate: the fast DAC outputs. The named form on rp-cli; the positional form of the old
 * tool by the old code, unchanged (legacy.cpp).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_body.h"
#include "gen_spec.h"
#include "legacy.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    if (!gentool::isNamedForm(argc, argv)) {
        return legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const gentool::Generate g = gentool::makeGenerate(ctx);
    return rp::cli::run(g.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return gentool::run(g, ctx, values, out); });
}
