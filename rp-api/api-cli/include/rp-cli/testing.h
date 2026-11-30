/**
 * @brief Helpers to run a tool body inside a unit test.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_TESTING_H
#define RP_CLI_TESTING_H

#include <string>
#include <vector>

#include "rp-cli/run.h"

namespace rp::cli::testing {

struct RunResult {
    int exitCode = 0;
    std::string out;  // everything written to stdout during the run (Output, printf, std::cout, write(1))
    std::string err;  // everything written to stderr during the run
};

// Runs the body through run() with the file descriptors 1 and 2 redirected to temporary files, so
// the old printing code of a tool (printf, puts, library printers) is captured as well.
// args do not include the program name; tool is used as argv[0].
// Not thread-safe: other threads writing to stdout/stderr during the run end up in the result.
auto runInProcess(const std::string& tool, const std::vector<std::string>& args, const Body& body) -> RunResult;
// The same for a tool with an option table (run(spec, ...)).
auto runInProcess(const ToolSpec& spec, const std::vector<std::string>& args, const SpecBody& body) -> RunResult;

}  // namespace rp::cli::testing

#endif  // RP_CLI_TESTING_H
