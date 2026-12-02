/**
 * @brief The text mode of the profiles tool and the dispatch of both modes.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef PROFILES_TEXT_MODE_H
#define PROFILES_TEXT_MODE_H

#include <string>

#include "profiles_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"
#include "rp-cli/spec.h"

namespace profiles {

// The text output of every action, byte for byte as before rp-cli: the OS scripts parse it
// (overlay.sh -f, startup.sh -i, getsysinfo.sh -f/-i/-n/-c, reboot.sh -v e3, bug_report.sh -p).
// Returns the old exit codes: the hw-profiles code for -f/-n/-i/-c/-p/-pa/-t/-w/-r, except that a
// failing -v is 6 (E_HW). Without an action: the help on stdout and 1, as before.
auto textAction(const rp::cli::ToolSpec& spec, const rp::cli::Values& values, rp::cli::Output& out) -> int;

// The body of run(): the text or the JSON mode; --status reads the board under `root` ("/" on the
// board, a directory tree in the tests).
auto dispatch(const Profiles& profiles, const rp::cli::Values& values, rp::cli::Output& out, const std::string& root = "/") -> int;

}  // namespace profiles

#endif  // PROFILES_TEXT_MODE_H
