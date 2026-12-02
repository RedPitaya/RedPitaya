/**
 * @brief Context::forModel: the profile of any model through the override of hw-profiles.
 *
 * The override functions are weak: a tool linked with rp-cli-board also loads with a hw-profiles
 * library older than them (the linker may take this object into any tool for an inline function
 * it also holds); forModel then says so.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <string>

#include "rp-cli/board.h"
#include "rp-cli/rp_codes.h"
#include "rp_hw-profiles.h"

#pragma weak rp_HPSetModelOverride
#pragma weak rp_HPClearModelOverride

namespace rp::cli::board {

auto Context::forModel(int id) -> Context {
    if (modelEnumName(id).empty()) {
        Json d = Json::object();
        d["model_id"] = id;
        return unavailable(Error{Exit::Param, "Unknown board model id " + std::to_string(id), {}, d});
    }
    if (&rp_HPSetModelOverride == nullptr || &rp_HPClearModelOverride == nullptr) {
        return unavailable(Error{Exit::Unsupported, "The hw-profiles library of this system has no model override (rp_HPSetModelOverride)", {}, Json::object()});
    }
    if (const int code = rp_HPSetModelOverride(static_cast<rp_HPeModels_t>(id)); code != RP_HP_OK) {
        return unavailable(fromHp(code, "rp_HPSetModelOverride(" + std::to_string(id) + ")"));
    }
    // cleared on every way out, also when a getter fails
    struct Clear {
        ~Clear() { rp_HPClearModelOverride(); }
    } clear;
    return fromBoard();
}

}  // namespace rp::cli::board
