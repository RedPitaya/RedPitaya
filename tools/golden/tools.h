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
#include "rp-cli/json.h"
#include "rp-cli/spec.h"

namespace golden {

struct Tool {
    std::string name;
    // The table for a board model; a tool whose ranges depend on the model calls
    // rp::cli::board::applyModel(spec, ctx) and gets one golden file per model.
    std::function<rp::cli::ToolSpec(const rp::cli::board::Context&)> make;
    // The directory of its README, relative to the root of the repository: README.md there is made
    // from README.intro.md (written by hand) and the description (of STEM_125_14_v1_1 for a tool
    // with one file per model). Empty: no README.
    std::string readmeDir = {};
    // A tool without an rp-cli table (rpsa_client) gives its description itself; `make` is unused.
    std::function<rp::cli::Json()> describe = {};
};

auto tools() -> std::vector<Tool>;

}  // namespace golden

#endif  // GOLDEN_TOOLS_H
