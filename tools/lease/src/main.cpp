/**
 * @brief lease: one owner of the board at a time, seen by every host (rp-cli).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "lease_body.h"
#include "lease_spec.h"
#include "rp-cli/run.h"

int main(int argc, char** argv) {
    const lease::LeaseTool tool = lease::makeLease();
    return rp::cli::run(tool.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return lease::run(tool, values, out); });
}
