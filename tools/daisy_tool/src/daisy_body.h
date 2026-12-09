/**
 * @brief The named form of daisy_tool (librp).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef DAISY_TOOL_BODY_H
#define DAISY_TOOL_BODY_H

#include <string>

#include "daisy_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace daisytool {

// root: the FPGA state, lease and locks ("/" on the board, a directory tree in the tests).
auto run(const Daisy& d, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, const std::string& root = "/") -> int;

}  // namespace daisytool

#endif  // DAISY_TOOL_BODY_H
