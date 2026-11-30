/**
 * @brief --describe: the machine-readable description of a tool (rp-cli-describe/1).
 *
 * Made from the option table, as --help. An MCP server builds the schemas of its tools from it,
 * and the CI keeps golden files of it, so every change of a tool's interface shows in a diff.
 * The format: schema/describe.schema.json. Every key is always present (null if there is no value);
 * hidden options are left out.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_DESCRIBE_H
#define RP_CLI_DESCRIBE_H

#include "rp-cli/json.h"
#include "rp-cli/spec.h"

namespace rp::cli {

inline constexpr const char* kDescribeSchema = "rp-cli-describe/1";

auto describe(const ToolSpec& spec) -> Json;

// A parsed or default value as JSON: bool, number or string; null for none.
auto valueToJson(const Value& value) -> Json;

}  // namespace rp::cli

#endif  // RP_CLI_DESCRIBE_H
