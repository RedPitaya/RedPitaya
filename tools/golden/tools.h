/**
 * @brief The list of the console tools whose --describe is kept as golden files.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef GOLDEN_TOOLS_H
#define GOLDEN_TOOLS_H

#include <functional>
#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/spec.h"

namespace golden {

struct Tool {
    std::string name;
    // The table for a board model; a tool whose ranges depend on the model calls
    // rp::cli::board::applyModel(spec, ctx) and gets one golden file per model.
    std::function<rp::cli::ToolSpec(const rp::cli::board::Context&)> make;
};

auto tools() -> std::vector<Tool>;

}  // namespace golden

#endif  // GOLDEN_TOOLS_H
