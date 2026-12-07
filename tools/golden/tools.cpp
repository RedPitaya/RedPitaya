/**
 * @brief The option tables of the console tools for the golden files.
 *
 * Every tool on rp-cli adds a line here. Its table comes from a spec source that needs only
 * rp-cli-core, rp-cli-board and hw-profiles (no librp, no registers): this file is built on the
 * build host without librp, so the build itself checks that rule.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "tools.h"

#include "acq_spec.h"
#include "check_spec.h"
#include "dio_spec.h"
#include "gen_spec.h"
#include "la_spec.h"
#include "lease_spec.h"
#include "meas_spec.h"
#include "profiles_spec.h"

namespace golden {

auto tools() -> std::vector<Tool> {
    return {
        {"profiles", [](const rp::cli::board::Context&) { return profiles::makeProfiles().spec; }},
        {"lease", [](const rp::cli::board::Context&) { return lease::makeLease().spec; }},
        {"rp-board-check", [](const rp::cli::board::Context&) { return boardcheck::makeCheck().spec; }},
        {"rp-generate", [](const rp::cli::board::Context& ctx) { return gentool::makeGenerate(ctx).spec; }},
        {"rp-acquire", [](const rp::cli::board::Context& ctx) { return acqtool::makeAcquire(ctx).spec; }},
        {"rp-measure", [](const rp::cli::board::Context& ctx) { return meastool::makeMeasure(ctx).spec; }},
        {"dio", [](const rp::cli::board::Context& ctx) { return diotool::makeDio(ctx).spec; }},
        {"rp-la", [](const rp::cli::board::Context& ctx) { return latool::makeLa(ctx).spec; }},
    };
}

}  // namespace golden
