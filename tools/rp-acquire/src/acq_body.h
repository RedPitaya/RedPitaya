/**
 * @brief The named form of acquire (librp).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef ACQ_BODY_H
#define ACQ_BODY_H

#include "acq_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace acqtool {

auto run(const Acquire& a, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out) -> int;

}  // namespace acqtool

#endif  // ACQ_BODY_H
