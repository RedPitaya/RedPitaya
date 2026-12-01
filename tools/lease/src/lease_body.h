/**
 * @brief The actions of the lease tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LEASE_BODY_H
#define LEASE_BODY_H

#include <string>

#include "lease_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace lease {

// The body of run(); `root`: "/" on the board, a directory tree in the tests.
auto run(const LeaseTool& tool, const rp::cli::Values& values, rp::cli::Output& out, const std::string& root = "/") -> int;

}  // namespace lease

#endif  // LEASE_BODY_H
