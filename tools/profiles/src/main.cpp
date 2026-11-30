/**
 * $Id$
 *
 * @brief The hardware profile of the board: text for the OS scripts and users, JSON for scripts
 *        and agents (rp-cli).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "profiles_spec.h"
#include "rp-cli/run.h"
#include "text_mode.h"

int main(int argc, char** argv) {
    const rp::cli::ToolSpec spec = profiles::makeSpec();
    return rp::cli::run(spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return profiles::dispatch(spec, values, out); });
}
