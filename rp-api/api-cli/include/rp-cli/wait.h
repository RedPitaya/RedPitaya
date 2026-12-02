/**
 * @brief Waiting with a deadline, and the stop on SIGINT/SIGTERM.
 *
 * Inside run(), the first SIGINT or SIGTERM only asks the tool to stop: waitUntil() and
 * checkInterrupted() throw E_INTERRUPTED, the stack unwinds, the cleanup actions run
 * (Output::onCleanup), the envelope carries the warnings, the exit code is 130. A second signal
 * ends the process at once, without cleanup (details.cleanup "skipped"): for a tool stuck in a
 * long call.
 *
 *   const auto deadline = Deadline::after(values.get<Duration>("timeout"));
 *   waitUntil([] { return triggered(); }, deadline, "the trigger");   // E_TIMEOUT / E_INTERRUPTED
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_WAIT_H
#define RP_CLI_WAIT_H

#include <chrono>
#include <functional>
#include <string>
#include <string_view>

#include "rp-cli/units.h"

namespace rp::cli {

class Deadline {
   public:
    static auto after(const Duration& d) -> Deadline;  // Duration::infinite: never
    static auto after(std::chrono::nanoseconds d) -> Deadline;
    static auto never() -> Deadline;

    auto expired() const -> bool;
    auto remaining() const -> std::chrono::nanoseconds;  // nanoseconds::max() if never
    auto isNever() const -> bool { return m_never; }
    auto timeout() const -> std::chrono::nanoseconds { return m_timeout; }  // what it was made with

   private:
    std::chrono::steady_clock::time_point m_end{};
    std::chrono::nanoseconds m_timeout{0};
    bool m_never = false;
};

// Calls `ready` until it gives true, sleeping `poll` in between. E_TIMEOUT when the deadline passes
// (details: waiting_for, waited_s, timeout_s), E_INTERRUPTED on a signal. `what`: "the trigger".
auto waitUntil(const std::function<bool()>& ready, const Deadline& deadline, std::string_view what,
               std::chrono::milliseconds poll = std::chrono::milliseconds(1)) -> void;

// A signal asked the tool to stop (inside run()).
auto interrupted() -> bool;
// E_INTERRUPTED if a signal came: for the long loops of a tool.
auto checkInterrupted() -> void;

namespace detail {
// The signal that asked to stop, 0 if none; set from the signal handler (async-signal-safe).
auto pendingSignal() -> int;
auto noteSignal(int signo) -> void;
auto resetSignal() -> void;
// E_INTERRUPTED for `signo` after a cooperative stop.
[[noreturn]] auto throwInterrupted(int signo) -> void;
auto signalName(int signo) -> const char*;
// Files to remove if the process ends at once (the second signal): the temporary files of
// files::Sink. A slot number, -1 if all slots are taken (the file then may stay behind).
auto registerTempPath(const std::string& path) -> int;
auto unregisterTempPath(int slot) -> void;
// Async-signal-safe: unlink of every registered path.
auto removeTempPaths() -> void;
}  // namespace detail

}  // namespace rp::cli

#endif  // RP_CLI_WAIT_H
