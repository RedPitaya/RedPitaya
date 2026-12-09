/**
 * @brief The new form of monitor (rp-cli): the actions in the text and the JSON mode.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef MONITOR_BODY_H
#define MONITOR_BODY_H

#include <string>

#include "monitor_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace monitor {

// The body of run(): the text mode prints what the old form of the same action prints (the old
// code runs for every action but --read, --write and --versions); the JSON mode gives the result.
auto run(const Monitor& m, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out) -> int;

// Tests: the root of /run/redpitaya/lease ("/" by default).
auto setLeaseRoot(const std::string& root) -> void;

}  // namespace monitor

#endif  // MONITOR_BODY_H
