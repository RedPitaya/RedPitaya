/**
 * @brief Waiting with a deadline, and the stop on SIGINT/SIGTERM.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/wait.h"

#include <csignal>
#include <string>
#include <thread>

#include "rp-cli/error.h"

namespace rp::cli {

namespace {

volatile std::sig_atomic_t g_pending = 0;  // the signal number; written by the handler

auto seconds(std::chrono::nanoseconds d) -> double {
    return std::chrono::duration<double>(d).count();
}

}  // namespace

namespace detail {

auto pendingSignal() -> int {
    return static_cast<int>(g_pending);
}

auto noteSignal(int signo) -> void {
    g_pending = signo;
}

auto resetSignal() -> void {
    g_pending = 0;
}

auto signalName(int signo) -> const char* {
    switch (signo) {
#ifdef SIGINT
        case SIGINT:
            return "SIGINT";
#endif
#ifdef SIGTERM
        case SIGTERM:
            return "SIGTERM";
#endif
        default:
            return "signal";
    }
}

auto throwInterrupted(int signo) -> void {
    Json d = Json::object();
    d["signal"] = signo;
    d["signal_name"] = signalName(signo);
    d["cleanup"] = "done";
    throw CliError(Error{Exit::Interrupted, std::string("Interrupted by ") + signalName(signo), {}, d});
}

}  // namespace detail

auto Deadline::after(const Duration& d) -> Deadline {
    return d.infinite ? never() : after(d.value);
}

auto Deadline::after(std::chrono::nanoseconds d) -> Deadline {
    Deadline x;
    x.m_timeout = d;
    x.m_end = std::chrono::steady_clock::now() + d;
    return x;
}

auto Deadline::never() -> Deadline {
    Deadline x;
    x.m_never = true;
    return x;
}

auto Deadline::expired() const -> bool {
    return !m_never && std::chrono::steady_clock::now() >= m_end;
}

auto Deadline::remaining() const -> std::chrono::nanoseconds {
    if (m_never) {
        return std::chrono::nanoseconds::max();
    }
    const auto left = m_end - std::chrono::steady_clock::now();
    return left.count() > 0 ? std::chrono::duration_cast<std::chrono::nanoseconds>(left) : std::chrono::nanoseconds(0);
}

auto interrupted() -> bool {
    return detail::pendingSignal() != 0;
}

auto checkInterrupted() -> void {
    if (const int signo = detail::pendingSignal(); signo != 0) {
        detail::throwInterrupted(signo);
    }
}

auto waitUntil(const std::function<bool()>& ready, const Deadline& deadline, std::string_view what, std::chrono::milliseconds poll) -> void {
    const auto start = std::chrono::steady_clock::now();
    for (;;) {
        if (ready()) {
            return;
        }
        checkInterrupted();
        if (deadline.expired()) {
            const auto waited = std::chrono::steady_clock::now() - start;
            Json d = Json::object();
            d["waiting_for"] = std::string(what);
            d["waited_s"] = seconds(waited);
            d["timeout_s"] = seconds(deadline.timeout());
            throw CliError(Error{Exit::Timeout, "Timed out after " + formatDuration(seconds(deadline.timeout())) + " waiting for " + std::string(what), {}, d});
        }
        const auto left = deadline.remaining();
        std::this_thread::sleep_for(left < poll ? left : std::chrono::nanoseconds(poll));
    }
}

}  // namespace rp::cli
