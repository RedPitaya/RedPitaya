/**
 * @brief The body of rp-measure (librp through rp::scope::Hw).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef MEAS_BODY_H
#define MEAS_BODY_H

#include "hw.h"
#include "meas_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace meastool {

// The board through `api` (rp::scope::boardHw() on the board, a FakeHw in the unit tests).
auto run(const Measure& m, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, rp::scope::Hw& api) -> int;

}  // namespace meastool

#endif  // MEAS_BODY_H
