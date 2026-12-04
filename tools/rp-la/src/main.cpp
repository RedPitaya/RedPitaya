/**
 * @brief rp-la: the logic analyzer (rp-cli). Needs the FPGA image "logic".
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "la_body.h"
#include "la_hw.h"
#include "la_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    const auto ctx = rp::cli::board::Context::fromBoard();
    const latool::La la = latool::makeLa(ctx);
    return rp::cli::run(la.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return latool::run(la, ctx, values, out, latool::boardLa()); });
}
