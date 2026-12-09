/**
 * @brief The option table of led_control (the named form) and the fields of its JSON result.
 *
 * No dependency on librp, rp_hw or hw-profiles: the table is also built on the build host (the
 * --describe golden files, the unit tests).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LED_CONTROL_SPEC_H
#define LED_CONTROL_SPEC_H

#include <string>
#include <vector>

#include "rp-cli/spec.h"

namespace ledtool {

// leds[] of get and set
struct LedFields {
    rp::cli::FieldRef name, enabled;
};

struct LedControl {
    rp::cli::ToolSpec spec;
    LedFields get, set;
};

auto makeLedControl() -> LedControl;

// The LEDs of the tool, in this order on every board model (the device tree of every model has
// led8 and led9; the Ethernet PHY is the same): MMC (LED8, yellow, SD card activity), HB (LED9,
// red, heartbeat), ETH (the LEDs on the Ethernet connector). The names of the SCPI commands
// LED:MMC, LED:HB, LED:ETH. The user LEDs LED0..LED7 are dio's.
auto ledNames() -> const std::vector<std::string>&;

// The named form: an argument that starts with "--" (and is not "--" alone). Everything else is
// the old form and runs the old code unchanged (the old tool took "--json" for a cluster of
// unknown short options and did nothing).
auto isNamedForm(int argc, char** argv) -> bool;

}  // namespace ledtool

#endif  // LED_CONTROL_SPEC_H
