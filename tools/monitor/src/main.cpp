/**
 * @brief monitor: the analog monitoring (XADC), the board identity, the slow DAC and the FPGA
 *        registers.
 *
 * Every old command line runs the old code (legacy.cpp) unchanged: the factory test scripts and
 * the OS scripts parse its output. A command line with an argument starting with "--" is the new
 * form on rp-cli: --json, --describe, --help, the long names of the actions, --read, --write.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "legacy.h"
#include "monitor_body.h"
#include "monitor_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char** argv) {
    if (!monitor::isNewForm(argc, argv)) {
        return monitor::legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const monitor::Monitor m = monitor::makeMonitor(ctx);
    return rp::cli::run(m.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return monitor::run(m, ctx, values, out); });
}
