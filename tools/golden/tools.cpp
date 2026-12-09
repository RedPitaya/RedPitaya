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
#include "bode_spec.h"
#include "calib_spec.h"
#include "check_spec.h"
#include "dio_spec.h"
#include "daisy_spec.h"
#include "gen_spec.h"
#include "la_spec.h"
#include "lcr_spec.h"
#include "lease_spec.h"
#include "led_spec.h"
#include "meas_spec.h"
#include "monitor_spec.h"
#include "option_table.h"
#include "profiles_spec.h"
#include "spectrum_spec.h"
#include "updater_spec.h"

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
        {"monitor", [](const rp::cli::board::Context& ctx) { return monitor::makeMonitor(ctx).spec; }, "tools/monitor"},
        {"rp-spectrum", [](const rp::cli::board::Context& ctx) { return spectool::makeSpectrum(ctx).spec; }, "tools/rp-spectrum"},
        {"bode", [](const rp::cli::board::Context& ctx) { return bodetool::makeBode(ctx).spec; }, "tools/bode"},
        {"lcr", [](const rp::cli::board::Context& ctx) { return lcrtool::makeLcr(ctx).spec; }, "tools/lcr"},
        {"led_control", [](const rp::cli::board::Context&) { return ledtool::makeLedControl().spec; }, "tools/led_control"},
        {"daisy_tool", [](const rp::cli::board::Context& ctx) { return daisytool::makeDaisy(ctx).spec; }, "tools/daisy_tool"},
        {"updater", [](const rp::cli::board::Context&) { return updater::makeUpdater().spec; }, "tools/updater"},
        {"calib", [](const rp::cli::board::Context& ctx) { return calibtool::makeCalib(ctx).spec; }, "tools/calib"},
        // the streaming client (host and board): its own table, the same description format
        {"rpsa_client", {}, "apps-tools/streaming_manager/src/rpsa_client", [] { return ClientOptions::describe("", ""); }},
    };
}

}  // namespace golden
