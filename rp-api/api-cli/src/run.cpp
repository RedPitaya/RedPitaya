/**
 * @brief Entry point of a console tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/run.h"

#include <atomic>
#include <cstring>
#include <exception>
#include <string>

#ifndef _WIN32
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace rp::cli {

namespace {

struct StandardFlags {
    OutputMode mode = OutputMode::Text;
    Verbosity verbosity = Verbosity::Normal;
};

// Removes the standard flags from argv in place; returns the new argc.
auto extractStandardFlags(int argc, char** argv, StandardFlags& flags) -> int {
    int out = argc > 0 ? 1 : 0;
    bool afterSeparator = false;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (!afterSeparator) {
            if (std::strcmp(arg, "--") == 0) {
                afterSeparator = true;
            } else if (std::strcmp(arg, "--json") == 0) {
                flags.mode = OutputMode::Json;
                continue;
            } else if (std::strcmp(arg, "--quiet") == 0) {
                flags.verbosity = Verbosity::Quiet;
                continue;
            } else if (std::strcmp(arg, "--verbose") == 0) {
                flags.verbosity = Verbosity::Verbose;
                continue;
            }
        }
        argv[out++] = argv[i];
    }
    if (argc > 0) {
        argv[out] = nullptr;
    }
    return out;
}

// Never throws: the last resort if building or printing the error itself fails (bad_alloc).
auto finishErrorNoThrow(Output& output, const Error& error) noexcept -> int {
    try {
        return output.finishError(error);
    } catch (...) {
        std::fputs(output.tool().c_str(), output.errStream());
        std::fputs(": error: ", output.errStream());
        std::fputs(error.message.c_str(), output.errStream());
        std::fputs("\n", output.errStream());
        std::fflush(output.errStream());
        return toInt(error.code);
    }
}

#ifndef _WIN32

// SIGINT/SIGTERM: the process ends with 130 and, unless the final line has already started to go out,
// an E_INTERRUPTED envelope (JSON mode) or an error line on stderr (text mode).
// The handler may only use async-signal-safe calls: the messages are prepared before the body runs,
// only elapsed_s is formatted in the handler (integer arithmetic, write()).
// Warnings collected before the signal are not in this envelope.
// Iteration 13 replaces this with a cooperative stop (cleanup of the hardware, then the envelope).
struct SignalContext {
    std::atomic<const Output*> output{nullptr};
    int outFd = -1;
    int errFd = -1;
    bool json = false;
    timespec start{};
    std::string jsonPrefixInt;  // envelope up to and including "elapsed_s":
    std::string jsonPrefixTerm;
    std::string textInt;
    std::string textTerm;
};

SignalContext g_signal;

auto writeAll(int fd, const char* data, size_t size) -> void {
    while (size > 0) {
        const ssize_t n = ::write(fd, data, size);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return;
        }
        data += n;
        size -= static_cast<size_t>(n);
    }
}

// "12.345678" without stdio or allocation.
auto formatElapsed(const timespec& start, char* buffer, size_t size) -> size_t {
    timespec now{};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    long long us = (static_cast<long long>(now.tv_sec) - start.tv_sec) * 1000000LL + (now.tv_nsec - start.tv_nsec) / 1000;
    if (us < 0) {
        us = 0;
    }
    char digits[24];
    size_t n = 0;
    long long secs = us / 1000000;
    do {
        digits[n++] = static_cast<char>('0' + secs % 10);
        secs /= 10;
    } while (secs > 0 && n < sizeof(digits));
    size_t pos = 0;
    while (n > 0 && pos < size) {
        buffer[pos++] = digits[--n];
    }
    long long frac = us % 1000000;
    if (pos + 7 <= size) {
        buffer[pos++] = '.';
        for (int i = 5; i >= 0; --i) {
            buffer[pos + static_cast<size_t>(i)] = static_cast<char>('0' + frac % 10);
            frac /= 10;
        }
        pos += 6;
    }
    return pos;
}

auto onTerminatingSignal(int signo) -> void {
    const Output* output = g_signal.output.load();
    if (output != nullptr && !output->finishing()) {
        if (g_signal.json) {
            const std::string& prefix = signo == SIGTERM ? g_signal.jsonPrefixTerm : g_signal.jsonPrefixInt;
            writeAll(g_signal.outFd, prefix.data(), prefix.size());
            char elapsed[48];
            writeAll(g_signal.outFd, elapsed, formatElapsed(g_signal.start, elapsed, sizeof(elapsed)));
            writeAll(g_signal.outFd, "}\n", 2);
        } else {
            const std::string& text = signo == SIGTERM ? g_signal.textTerm : g_signal.textInt;
            writeAll(g_signal.errFd, text.data(), text.size());
        }
    }
    ::_exit(toInt(Exit::Interrupted));
}

auto interruptedEnvelopePrefix(const std::string& tool, int signo, const char* name) -> std::string {
    Json env = Json::object();
    env["schema"] = kEnvelopeSchema;
    env["tool"] = tool;
    env["ok"] = false;
    auto& e = env["error"];
    e["code"] = toInt(Exit::Interrupted);
    e["name"] = exitName(Exit::Interrupted);
    e["message"] = std::string("Interrupted by ") + name;
    e["remedy"] = defaultRemedy(Exit::Interrupted);
    e["details"]["signal"] = signo;
    e["details"]["signal_name"] = name;
    env["warnings"] = Json::array();
    env["elapsed_s"] = 0;
    std::string text = toString(env);
    // cut the placeholder value: the handler appends the elapsed time and "}"
    const auto pos = text.rfind("\"elapsed_s\":");
    return text.substr(0, pos + std::strlen("\"elapsed_s\":"));
}

// Installs the handlers for the lifetime of one run(); keeps SIG_IGN (nohup) and restores the
// previous dispositions at the end.
class SignalGuard {
   public:
    explicit SignalGuard(const Output& output) {
        g_signal.outFd = ::fileno(output.outStream());
        g_signal.errFd = ::fileno(output.errStream());
        g_signal.json = output.isJson();
        ::clock_gettime(CLOCK_MONOTONIC, &g_signal.start);
        g_signal.jsonPrefixInt = interruptedEnvelopePrefix(output.tool(), SIGINT, "SIGINT");
        g_signal.jsonPrefixTerm = interruptedEnvelopePrefix(output.tool(), SIGTERM, "SIGTERM");
        g_signal.textInt = output.tool() + ": error: Interrupted by SIGINT\n";
        g_signal.textTerm = output.tool() + ": error: Interrupted by SIGTERM\n";
        g_signal.output.store(&output);
        install(SIGINT, m_oldInt, m_installedInt);
        install(SIGTERM, m_oldTerm, m_installedTerm);
    }
    ~SignalGuard() {
        if (m_installedInt) {
            ::sigaction(SIGINT, &m_oldInt, nullptr);
        }
        if (m_installedTerm) {
            ::sigaction(SIGTERM, &m_oldTerm, nullptr);
        }
        g_signal.output.store(nullptr);
    }
    SignalGuard(const SignalGuard&) = delete;
    auto operator=(const SignalGuard&) -> SignalGuard& = delete;

   private:
    static auto install(int signo, struct sigaction& old, bool& installed) -> void {
        installed = false;
        if (::sigaction(signo, nullptr, &old) != 0 || old.sa_handler == SIG_IGN) {
            return;
        }
        struct sigaction action {};
        action.sa_handler = onTerminatingSignal;
        sigemptyset(&action.sa_mask);
        sigaddset(&action.sa_mask, SIGINT);
        sigaddset(&action.sa_mask, SIGTERM);
        installed = ::sigaction(signo, &action, nullptr) == 0;
    }

    struct sigaction m_oldInt {};
    struct sigaction m_oldTerm {};
    bool m_installedInt = false;
    bool m_installedTerm = false;
};

#else

class SignalGuard {
   public:
    explicit SignalGuard(const Output&) {}
};

#endif

}  // namespace

namespace detail {

auto runWithStreams(std::string_view tool, int argc, char** argv, const Body& body, std::FILE* out, std::FILE* err) -> int {
    StandardFlags flags;
    const int rest = extractStandardFlags(argc, argv, flags);
    Output output(std::string(tool), flags.mode, flags.verbosity, out, err);
    SignalGuard signals(output);
    try {
        const int code = body(rest, argv, output);
        if (output.finished()) {
            return code;
        }
        if (code == 0) {
            return output.finishOk();
        }
        if (output.isJson()) {
            Json details = Json::object();
            details["exit_code"] = code;
            return output.finishError(Error{Exit::Generic, "Failed with exit code " + std::to_string(code), {}, std::move(details)});
        }
        return code;
    } catch (const CliError& e) {
        return finishErrorNoThrow(output, e.error());
    } catch (const std::exception& e) {
        return finishErrorNoThrow(output, Error{Exit::Internal, std::string("Unhandled exception: ") + e.what(), {}, Json::object()});
    } catch (...) {
        return finishErrorNoThrow(output, Error{Exit::Internal, "Unhandled exception of unknown type", {}, Json::object()});
    }
}

}  // namespace detail

auto run(std::string_view tool, int argc, char** argv, const Body& body) -> int {
    return detail::runWithStreams(tool, argc, argv, body, stdout, stderr);
}

}  // namespace rp::cli
