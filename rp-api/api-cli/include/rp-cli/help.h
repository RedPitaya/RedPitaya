/**
 * @brief --help and --version made from the option table.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_HELP_H
#define RP_CLI_HELP_H

#include <string>

#include "rp-cli/json.h"
#include "rp-cli/spec.h"

namespace rp::cli {

// The help text, wrapped to `width` columns (0: $COLUMNS, else 80; never below 40).
auto renderHelp(const ToolSpec& spec, int width = 0) -> std::string;
// "<tool> <version>-<revision>" of the ecosystem build.
auto renderVersion(const ToolSpec& spec) -> std::string;
// {"tool": ..., "version": ..., "revision": ...}
auto versionJson(const ToolSpec& spec) -> Json;

}  // namespace rp::cli

#endif  // RP_CLI_HELP_H
