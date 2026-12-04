/**
 * @brief The body of rp-la on LaHw (librp-la on the board, a fake in the tests).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_LA_BODY_H
#define RP_LA_BODY_H

#include <string>

#include "la_hw.h"
#include "la_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/fpga.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace latool {

// What the body needs of the board besides librp-la: the file tree of the FPGA state and locks, and
// how overlay.sh runs (the tests give a tree and a fake).
struct Env {
    std::string root = "/";
    rp::cli::board::CommandRunner runCommand = rp::cli::board::runCommand;
};

auto run(const La& la, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out, LaHw& hw, const Env& env = {}) -> int;

}  // namespace latool

#endif  // RP_LA_BODY_H
