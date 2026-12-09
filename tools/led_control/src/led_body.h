/**
 * @brief The named form of led_control: get and set (rp_hw).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LED_CONTROL_BODY_H
#define LED_CONTROL_BODY_H

#include <string>

#include "led_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace ledtool {

// root: where the lease and the subsystem locks are ("/" on the board, a directory in the tests).
auto run(const LedControl& l, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, const std::string& root = "/") -> int;

}  // namespace ledtool

#endif  // LED_CONTROL_BODY_H
