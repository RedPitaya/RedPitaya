/**
 * @brief Locks of the board's subsystems between console tools (rp-cli-board).
 *
 *   const auto lock = board::SubsystemLock::take("fast_dac", "generate");   // E_BUSY if another tool has it
 *
 * Subsystems: fast_adc, fast_dac, dio, slow_analog, la, and board for what changes all of them (a
 * reset, loading an FPGA image). board excludes every other one: its taker holds every lock, the
 * taker of a subsystem holds board shared. flock(2) on /run/redpitaya/lock/<name>.lock: the kernel
 * drops a lock on any exit, a crash too. The taker writes pid, tool, start time and command line
 * into the file, so a tool that finds the lock taken can name who has it.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_LOCKS_H
#define RP_CLI_LOCKS_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rp-cli/fpga.h"

namespace rp::cli::board {

// "fast_adc", "fast_dac", "dio", "slow_analog", "la", "board"
auto subsystems() -> const std::vector<std::string>&;
// "the fast ADC (acquisition)", ...
auto subsystemTitle(std::string_view name) -> std::string;

class SubsystemLock {
   public:
    // Takes the lock now or throws E_BUSY naming the holder (details: holder "tool", subsystem,
    // pid, tool, since, args); an unknown name is E_INTERNAL (a mistake of the tool).
    static auto take(std::string_view subsystem, std::string_view tool, const std::string& root = "/") -> SubsystemLock;

    SubsystemLock(SubsystemLock&& other) noexcept;
    auto operator=(SubsystemLock&& other) noexcept -> SubsystemLock&;
    SubsystemLock(const SubsystemLock&) = delete;
    auto operator=(const SubsystemLock&) -> SubsystemLock& = delete;
    ~SubsystemLock();

   private:
    SubsystemLock() = default;
    std::vector<int> m_fds;  // closing them drops the locks
};

// The locks other processes hold now, from /proc/locks (nothing is taken to find out): one Holder
// "tool" per held subsystem, with the pid and what the taker wrote.
auto lockHolders(const std::string& root = "/") -> std::vector<Holder>;

}  // namespace rp::cli::board

#endif  // RP_CLI_LOCKS_H
