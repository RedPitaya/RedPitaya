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

// A README from a --describe document (rp-cli-describe/1): `intro` (written by hand: what the tool
// does, its particulars; empty: "# <tool>" and the summary), then the reference part made from the
// description: actions, options by group ("Other" for the ones without a group), the standard
// options in one line, examples, exit codes and the result fields. No version, date or terminal
// width: the same description gives the same text. tools/golden keeps the READMEs up to date.
auto renderMarkdown(const Json& describe, const std::string& intro = "") -> std::string;

}  // namespace rp::cli

#endif  // RP_CLI_HELP_H
