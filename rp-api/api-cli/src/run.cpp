/**
 * @brief Entry point of a console tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/run.h"

#include <atomic>
#include <cstring>
#include <exception>
#include <optional>
#include <string>
#include <vector>

#include "rp-cli/describe.h"
#include "rp-cli/help.h"
#include "rp-cli/wait.h"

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
    bool help = false;  // run(spec): answered before the full parse
    bool version = false;
    bool describe = false;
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
    // the first signal asks the tool to stop (wait.h): it cleans up and prints the envelope itself
    if (detail::pendingSignal() == 0) {
        detail::noteSignal(signo);
        return;
    }
    // the second one: at once, without cleanup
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
    detail::removeTempPaths();  // a file being written is not left half done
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
    e["details"]["cleanup"] = "skipped";  // the second signal: the process ends at once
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
        g_signal.textInt = output.tool() + ": error: Interrupted by SIGINT (a second signal: no cleanup)\n";
        g_signal.textTerm = output.tool() + ": error: Interrupted by SIGTERM (a second signal: no cleanup)\n";
        detail::resetSignal();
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

namespace {

// The body's code and exceptions into the exit code; prints the envelope if the body did not.
auto complete(Output& output, const std::function<int()>& body) -> int {
    // the cleanup actions, then: a signal came - E_INTERRUPTED (130), whatever the body ended with
    const auto afterBody = [&output]() -> std::optional<int> {
        output.runCleanup();
        if (const int signo = detail::pendingSignal(); signo != 0) {
            if (output.finished()) {
                return toInt(Exit::Interrupted);  // the envelope was out before the signal
            }
            try {
                detail::throwInterrupted(signo);
            } catch (const CliError& e) {
                return finishErrorNoThrow(output, e.error());
            }
        }
        return std::nullopt;
    };
    try {
        const int code = body();
        if (const auto stopped = afterBody()) {
            return *stopped;
        }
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
        const Error error = e.error();
        if (const auto stopped = afterBody()) {
            return *stopped;
        }
        return finishErrorNoThrow(output, error);
    } catch (const std::exception& e) {
        const std::string what = e.what();
        if (const auto stopped = afterBody()) {
            return *stopped;
        }
        return finishErrorNoThrow(output, Error{Exit::Internal, "Unhandled exception: " + what, {}, Json::object()});
    } catch (...) {
        if (const auto stopped = afterBody()) {
            return *stopped;
        }
        return finishErrorNoThrow(output, Error{Exit::Internal, "Unhandled exception of unknown type", {}, Json::object()});
    }
}

// The output mode and verbosity before the full parse, so that a parse error already comes in the
// right form. Only the standard options the tool did not take for itself count.
auto scanStandardFlags(const ToolSpec& spec, int argc, char** argv) -> StandardFlags {
    StandardFlags flags;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--") {
            break;
        }
        const OptionSpec* help = spec.findOption("help");
        if (spec.hasStandard("help") && (arg == "--help" || (help->shortLetter() != 0 && arg == std::string("-") + help->shortLetter()))) {
            flags.help = true;
        } else if (arg == "--version" && spec.hasStandard("version")) {
            flags.version = true;
        } else if (arg == "--describe" && spec.hasStandard("describe")) {
            flags.describe = true;
        } else if (arg == "--json" && spec.hasStandard("json")) {
            flags.mode = OutputMode::Json;
        } else if (arg == "--quiet" && spec.hasStandard("quiet")) {
            flags.verbosity = Verbosity::Quiet;
        } else if (arg == "--verbose" && spec.hasStandard("verbose")) {
            flags.verbosity = Verbosity::Verbose;
        }
    }
    return flags;
}

auto tableProblems(const std::vector<std::string>& problems) -> Error {
    Json list = Json::array();
    for (const auto& p : problems) {
        list.pushBack(p);
    }
    Json details = Json::object();
    details["problems"] = std::move(list);
    return Error{Exit::Internal, "The option table of the tool is wrong: " + problems.front(), {}, std::move(details)};
}

}  // namespace

namespace detail {

auto runWithStreams(std::string_view tool, int argc, char** argv, const Body& body, std::FILE* out, std::FILE* err) -> int {
    StandardFlags flags;
    const int rest = extractStandardFlags(argc, argv, flags);
    Output output(std::string(tool), flags.mode, flags.verbosity, out, err);
    SignalGuard signals(output);
    return complete(output, [&] { return body(rest, argv, output); });
}

auto runSpecWithStreams(const ToolSpec& spec, int argc, char** argv, const SpecBody& body, std::FILE* out, std::FILE* err) -> int {
    const StandardFlags flags = scanStandardFlags(spec, argc, argv);
    Output output(spec.name(), flags.mode, flags.verbosity, out, err);
    output.bind(&spec);
    SignalGuard signals(output);
    return complete(output, [&]() -> int {
        if (const auto problems = spec.validate(); !problems.empty()) {
            throw CliError(tableProblems(problems));
        }
        // --describe, --help and --version win over everything else on the command line, also over a
        // missing required argument ("acquire --help" without SIZE)
        if (flags.describe) {
            // always JSON, without an envelope: it is read by programs
            return output.finishRaw(toString(describe(spec)));
        }
        if (flags.help) {
            output.skipResultCheck();
            const std::string text = renderHelp(spec);
            if (output.isJson()) {
                output.result()["help"] = text;
            } else {
                std::fputs(text.c_str(), output.text());
            }
            return 0;
        }
        if (flags.version) {
            output.skipResultCheck();
            if (output.isJson()) {
                output.result() = versionJson(spec);
            } else {
                std::fputs((renderVersion(spec) + "\n").c_str(), output.text());
            }
            return 0;
        }
        const Values values = parse(spec, argc, argv);
        output.setAction(values.action());
        for (const auto& use : values.deprecatedUses()) {
            Json details = Json::object();
            details["form"] = use.form;
            details["since"] = use.info.since;
            details["replacement"] = use.info.replacement;
            details["note"] = use.info.note;
            std::string message = "'" + use.form + "' is deprecated";
            if (!use.info.since.empty()) {
                message += " since " + use.info.since;
            }
            if (!use.info.replacement.empty()) {
                message += ": use " + use.info.replacement;
            }
            output.warn(message, std::move(details));
        }
        if (!spec.modelProblem().empty()) {
            Json details = Json::object();
            details["reason"] = spec.modelProblem();
            output.warn("The board model is not known (" + spec.modelProblem() + "): the ranges of the model are not checked", std::move(details));
        }
        return body(values, output);
    });
}

}  // namespace detail

auto run(std::string_view tool, int argc, char** argv, const Body& body) -> int {
    return detail::runWithStreams(tool, argc, argv, body, stdout, stderr);
}

auto run(const ToolSpec& spec, int argc, char** argv, const SpecBody& body) -> int {
    return detail::runSpecWithStreams(spec, argc, argv, body, stdout, stderr);
}

}  // namespace rp::cli
