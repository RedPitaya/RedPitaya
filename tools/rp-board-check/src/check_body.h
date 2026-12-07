/**
 * @brief The body of rp-board-check.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_BOARD_CHECK_BODY_H
#define RP_BOARD_CHECK_BODY_H

#include <string>

#include "check_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace boardcheck {

// root: "/" on the board, a directory tree in the tests.
auto run(const Check& c, const rp::cli::Values& values, rp::cli::Output& out, const std::string& root = "/") -> int;

}  // namespace boardcheck

#endif
