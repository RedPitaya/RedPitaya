/**
 * @brief The option tables of the console tools for the golden files.
 *
 * Every tool on rp-cli adds a line here. Its table comes from a spec source that needs only
 * rp-cli-core, rp-cli-board and hw-profiles (no librp, no registers): this file is built on the
 * build host without librp, so the build itself checks that rule. The third column is the
 * directory of the tool's README (README.intro.md there is written by hand).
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
#include "option_table.h"
#include "profiles_spec.h"

namespace golden {

auto tools() -> std::vector<Tool> {
    return {
        {"profiles", [](const rp::cli::board::Context&) { return profiles::makeProfiles().spec; }, "tools/profiles"},
        {"lease", [](const rp::cli::board::Context&) { return lease::makeLease().spec; }, "tools/lease"},
        {"rp-board-check", [](const rp::cli::board::Context&) { return boardcheck::makeCheck().spec; }, "tools/rp-board-check"},
        {"rp-generate", [](const rp::cli::board::Context& ctx) { return gentool::makeGenerate(ctx).spec; }, "tools/rp-generate"},
        {"rp-acquire", [](const rp::cli::board::Context& ctx) { return acqtool::makeAcquire(ctx).spec; }, "tools/rp-acquire"},
        {"rp-measure", [](const rp::cli::board::Context& ctx) { return meastool::makeMeasure(ctx).spec; }, "tools/rp-measure"},
        {"dio", [](const rp::cli::board::Context& ctx) { return diotool::makeDio(ctx).spec; }, "tools/dio"},
        {"rp-la", [](const rp::cli::board::Context& ctx) { return latool::makeLa(ctx).spec; }, "tools/rp-la"},
        // the streaming client (host and board): its own table, the same description format
        {"rpsa_client", {}, "apps-tools/streaming_manager/src/rpsa_client", [] { return ClientOptions::describe("", ""); }},
    };
}

}  // namespace golden
