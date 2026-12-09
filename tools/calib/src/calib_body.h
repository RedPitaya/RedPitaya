/**
 * @brief The body of the new form of calib: read, and the destructive actions through the old code.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef CALIB_BODY_H
#define CALIB_BODY_H

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "calib_report.h"
#include "calib_spec.h"
#include "rp-cli/board.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace calibtool {

// Runs the old command line (argv without the program name, e.g. {"-wnm"}) and returns its exit
// code. stdoutToStderr: its stdout goes to stderr (JSON mode: stdout carries only the envelope).
using LegacyRunner = std::function<int(const std::vector<std::string>& args, bool stdoutToStderr)>;

// The old flags of a destructive action of the new form: write --factory --new_format -> "-wfn".
auto legacyArgs(const std::string& action, const rp::cli::Values& values) -> std::string;

// The old code in a child process (fork): exit() inside it can not end this one.
auto forkLegacyRunner() -> LegacyRunner;

struct Env {
    ZoneReader reader;
    LegacyRunner legacy;
    std::function<uint64_t()> now;  // Unix time of a backup; empty: time()
};

auto run(const Calib& c, const rp::cli::board::Context& ctx, const Env& env, const rp::cli::Values& values, rp::cli::Output& out) -> int;

}  // namespace calibtool

#endif  // CALIB_BODY_H
