/**
 * @brief The actions of the named form of generate (librp).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef GEN_BODY_H
#define GEN_BODY_H

#include "gen_spec.h"
#include "hw.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"
#include "rp-cli/wait.h"

namespace gentool {

// The board through `api` (rp::scope::boardHw() on the board, a FakeHw in the unit tests).
auto run(const Generate& g, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, rp::scope::Hw& api) -> int;

}  // namespace gentool

#endif  // GEN_BODY_H
