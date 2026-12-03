/**
 * @brief What every scope tool does first (see session.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "session.h"

#include <memory>

#include "rp-cli/locks.h"
#include "rp-cli/rp_codes.h"

namespace rp::scope {

namespace board = rp::cli::board;

auto holdLock(const char* subsystem, const char* tool, rp::cli::Output& out, const std::string& root) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take(subsystem, tool, root));
    out.onCleanup(std::string("release the ") + subsystem + " lock", [lock]() mutable { lock.reset(); });
}

auto initApi(Hw& api, bool debugRegisters, rp::cli::Output& out) -> void {
    RP_CLI_TRY(api.init(debugRegisters));
    out.onCleanup("release librp", [&api] { api.release(); });
}

}  // namespace rp::scope
