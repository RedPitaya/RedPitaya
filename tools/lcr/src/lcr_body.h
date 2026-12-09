/**
 * @brief The named form of lcr (rp-cli) over LcrHw.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LCR_BODY_H
#define LCR_BODY_H

#include <chrono>

#include "lcr_hw.h"
#include "lcr_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace lcrtool {

// The board through `hw` (boardHw() on the board, a fake in the unit tests). `settle`: the wait of
// the old tool (0.5 s); the tests make it short.
auto run(const Lcr& l, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, LcrHw& hw,
         std::chrono::milliseconds settle = std::chrono::milliseconds(500)) -> int;

}  // namespace lcrtool

#endif  // LCR_BODY_H
