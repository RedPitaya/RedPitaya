/**
 * @brief Entry point of a console tool.
 *
 * This first version knows only the standard output flags. The option table and its parsing
 * come later; until then a tool keeps its own argument parsing in the body.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_RUN_H
#define RP_CLI_RUN_H

#include <cstdio>
#include <functional>
#include <string_view>

#include "rp-cli/output.h"

namespace rp::cli {

// argc/argv without the standard flags; argv[argc] is nullptr.
using Body = std::function<int(int argc, char** argv, Output& out)>;

// 1. Removes the standard flags --json, --quiet, --verbose from argv (not after "--"), the last of
//    --quiet/--verbose wins.
// 2. Calls the body with an Output in the chosen mode.
// 3. Error handling: CliError -> its code; std::exception and anything else -> E_INTERNAL.
// 4. If the body returns without finishing the output: 0 -> success envelope; nonzero -> in JSON
//    mode an E_GENERIC error envelope and exit code 1, in text mode the body's code unchanged.
auto run(std::string_view tool, int argc, char** argv, const Body& body) -> int;

namespace detail {
// The same with explicit streams (tests).
auto runWithStreams(std::string_view tool, int argc, char** argv, const Body& body, std::FILE* out, std::FILE* err) -> int;
}  // namespace detail

}  // namespace rp::cli

#endif  // RP_CLI_RUN_H
