/**
 * @brief rp-generate: the fast DAC outputs (rp-cli). The old generate is a separate tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_body.h"
#include "gen_spec.h"
#include "hw.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    const auto ctx = rp::cli::board::Context::fromBoard();
    const gentool::Generate g = gentool::makeGenerate(ctx);
    return rp::cli::run(g.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return gentool::run(g, ctx, values, out, rp::scope::boardHw()); });
}
