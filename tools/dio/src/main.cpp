/**
 * @brief dio: digital pins, LEDs, slow analog inputs and outputs (rp-cli).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "dio_body.h"
#include "dio_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char** argv) {
    const auto ctx = rp::cli::board::Context::fromBoard();
    const diotool::Dio d = diotool::makeDio(ctx);
    return rp::cli::run(d.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return diotool::run(d, ctx, values, out); });
}
