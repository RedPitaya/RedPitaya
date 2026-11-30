/**
 * @brief JSON mode of the profiles tool (--json).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef PROFILES_JSON_MODE_H
#define PROFILES_JSON_MODE_H

#include <string>
#include <vector>

#include "profiles_spec.h"
#include "rp-cli/json.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace profiles {

// A profile field whose getter failed; it is null in the JSON and reported as a warning.
struct Failure {
    std::string field;  // path in the profile, e.g. "fast_adc.gain[1].hv"
    int hpCode;         // RP_HP_* code of the getter
};

// The full profile of the board as JSON. Throws CliError(E_HW) if the board model cannot be read;
// any other failing getter leaves its field null and is appended to failures.
auto readProfile(const Profiles& profiles, std::vector<Failure>& failures) -> rp::cli::Json;

// Value at a dotted path ("fast_adc.bits"); nullptr if a part is missing.
auto findPath(const rp::cli::Json& root, const std::string& path) -> const rp::cli::Json*;

// The tool's body in JSON mode: the action of the parsed command line.
auto jsonAction(const Profiles& profiles, const rp::cli::Values& values, rp::cli::Output& out) -> int;

}  // namespace profiles

#endif  // PROFILES_JSON_MODE_H
