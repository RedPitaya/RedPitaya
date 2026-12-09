/**
 * @brief led_control: the system LEDs. The old form (-y, -r, -e, -z, -f) by the old code,
 *        unchanged (legacy.cpp); an argument that starts with "--" selects the named form on rp-cli.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "led_body.h"
#include "led_spec.h"
#include "legacy.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

int main(int argc, char* argv[]) {
    if (!ledtool::isNamedForm(argc, argv)) {
        return legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const ledtool::LedControl l = ledtool::makeLedControl();
    return rp::cli::run(l.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return ledtool::run(l, ctx, values, out); });
}
