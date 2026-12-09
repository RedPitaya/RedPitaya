/**
 * @brief daisy_tool: the daisy chain and the trigger output. The old form by the old code,
 *        unchanged (legacy.cpp); an argument that starts with "--" selects the named form on rp-cli.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "daisy_body.h"
#include "daisy_spec.h"
#include "legacy.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    if (!daisytool::isNamedForm(argc, argv)) {
        return legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const daisytool::Daisy d = daisytool::makeDaisy(ctx);
    return rp::cli::run(d.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return daisytool::run(d, ctx, values, out); });
}
