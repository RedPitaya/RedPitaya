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
#include "rp-cli/parse.h"
#include "rp-cli/spec.h"

namespace rp::cli {

// argc/argv without the standard flags; argv[argc] is nullptr.
using Body = std::function<int(int argc, char** argv, Output& out)>;

// 1. Removes the standard flags --json, --quiet, --verbose from argv (not after "--"), the last of
//    --quiet/--verbose wins.
// 2. Calls the body with an Output in the chosen mode.
// 3. Error handling: CliError -> its code; std::exception and anything else -> E_INTERNAL.
// 4. If the body returns without finishing the output: 0 -> success envelope; nonzero -> in JSON
//    mode an E_GENERIC error envelope and exit code 1, in text mode the body's code unchanged.
// 5. The cleanup actions (Output::onCleanup) run before that, on every ending.
// 6. SIGINT/SIGTERM: the first asks the body to stop (wait.h) and ends in E_INTERRUPTED (130) after
//    the cleanup; a second one ends the process at once with a prebuilt envelope, no cleanup.
auto run(std::string_view tool, int argc, char** argv, const Body& body) -> int;

// The tool's body with the parsed values.
using SpecBody = std::function<int(const Values& values, Output& out)>;

// The entry point of a tool with an option table:
// 1. the output mode from --json/--quiet/--verbose (the standard options the tool did not take);
// 2. the table checked (a wrong table is E_INTERNAL: a mistake of the tool), the command line parsed
//    (E_PARAM/E_RANGE in the chosen mode);
// 3. --help and --version answered from the table (in JSON mode as the result);
// 4. the body called; its code and exceptions handled as by the run() above.
auto run(const ToolSpec& spec, int argc, char** argv, const SpecBody& body) -> int;

namespace detail {
// The same with explicit streams (tests).
auto runWithStreams(std::string_view tool, int argc, char** argv, const Body& body, std::FILE* out, std::FILE* err) -> int;
auto runSpecWithStreams(const ToolSpec& spec, int argc, char** argv, const SpecBody& body, std::FILE* out, std::FILE* err) -> int;
}  // namespace detail

}  // namespace rp::cli

#endif  // RP_CLI_RUN_H
