/**
 * @brief What every scope tool does first: check the FPGA image, take the locks, map librp; all
 * released by the cleanup of rp::cli::run in the right order (librp before the locks).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_SCOPE_SESSION_H
#define RP_SCOPE_SESSION_H

#include <string>

#include "hw.h"
#include "rp-cli/output.h"

namespace rp::scope {

// The image the scope tools work with.
constexpr const char* kImage = "v0.94";

// The lock of a subsystem ("fast_adc", "fast_dac"), held until the end of the cleanup of run():
// another tool must not start on the hardware while this one still puts it back. Taken before
// librp is initialized, so it is released after librp. E_BUSY naming the holder.
auto holdLock(const char* subsystem, const char* tool, rp::cli::Output& out, const std::string& root) -> void;

// librp maps the FPGA registers without a reset of the board. It is released as the last cleanup
// action of run(), after the others (stop the acquisition, turn an output off) that still need the
// registers: a release in a destructor would come first, when the body ends.
auto initApi(Hw& api, bool debugRegisters, rp::cli::Output& out) -> void;

}  // namespace rp::scope

#endif  // RP_SCOPE_SESSION_H
