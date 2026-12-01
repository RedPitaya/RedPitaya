/**
 * @brief The naming rules of the option tables, checked with the golden files (tools/golden) and
 * in unit tests, not when a tool runs: a name that breaks a rule must not stop a tool on a board.
 *
 * - option, action and argument names: snake_case, [a-z][a-z0-9_]* ("print_all", not "print-all";
 *   the command-line forms are free: "--print-all");
 * - a result field with a unit: its last name is the suffix of the unit or ends with "_" and the
 *   suffix ("rate_hz" for Hz, "full_scale_v" for V, "bits" for bit), so a reader of the JSON sees
 *   the unit without --describe;
 * - a unit without a suffix rule is a problem too: add it to the table in lint.cpp;
 * - every example parses with the table (checkExamples): --describe must not offer an agent a
 *   command line the tool rejects.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_LINT_H
#define RP_CLI_LINT_H

#include <string>
#include <string_view>
#include <vector>

#include "rp-cli/spec.h"

namespace rp::cli {

// One line per broken rule; empty when the table follows them.
auto lintNames(const ToolSpec& spec) -> std::vector<std::string>;
// Every example of the table parsed as a command line (split at spaces); one line per example the
// parser rejects, with its error.
auto checkExamples(const ToolSpec& spec) -> std::vector<std::string>;
// The name suffix of a unit: "hz" for "Hz", "bits" for "bit"; nullptr if the table has no rule.
auto unitSuffix(std::string_view unit) -> const char*;

}  // namespace rp::cli

#endif  // RP_CLI_LINT_H
