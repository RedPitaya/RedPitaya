/**
 * @brief profiles --status: who holds the board (rp-cli-board), in the text and the JSON mode.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef PROFILES_STATUS_H
#define PROFILES_STATUS_H

#include <string>

#include "profiles_spec.h"
#include "rp-cli/output.h"

namespace profiles {

// Always 0: a report, not an attempt to take the board. `root`: "/" on the board, a directory
// tree in the tests.
auto statusAction(const Profiles& profiles, rp::cli::Output& out, const std::string& root = "/") -> int;

}  // namespace profiles

#endif  // PROFILES_STATUS_H
