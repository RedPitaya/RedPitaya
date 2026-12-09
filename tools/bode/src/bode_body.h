/**
 * @brief The named form of bode (rp-cli) over BodeHw.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef BODE_BODY_H
#define BODE_BODY_H

#include "bode_hw.h"
#include "bode_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace bodetool {

// The board through `hw` (boardHw() on the board, a fake in the unit tests).
auto run(const Bode& b, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, BodeHw& hw) -> int;

}  // namespace bodetool

#endif  // BODE_BODY_H
