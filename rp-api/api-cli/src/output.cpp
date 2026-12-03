/**
 * @brief Output of a console tool: text mode or one JSON envelope on stdout.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/output.h"

#include "rp-cli/spec.h"

#include <cerrno>
#include <cmath>
#include <cstring>
#include <utility>

namespace rp::cli {

Output::Output(std::string tool, OutputMode mode, Verbosity verbosity, std::FILE* out, std::FILE* err)
    : m_tool(std::move(tool)), m_mode(mode), m_verbosity(verbosity), m_out(out), m_err(err), m_start(std::chrono::steady_clock::now()) {}

auto Output::result() -> Json& {
    return m_result;
}

auto Output::set(FieldRef field, Json value) -> void {
    set(field, {}, std::move(value));
}

auto Output::set(FieldRef field, std::initializer_list<size_t> indices, Json value) -> void {
    if (m_spec == nullptr) {
        throw CliError(Error{Exit::Internal, "Output::set without a bound option table", {}, Json::object()});
    }
    setField(m_result, m_spec->fieldAt(field), indices, std::move(value));
}

auto Output::set(FieldRef field, const std::vector<size_t>& indices, Json value) -> void {
    if (m_spec == nullptr) {
        throw CliError(Error{Exit::Internal, "Output::set without a bound option table", {}, Json::object()});
    }
    setField(m_result, m_spec->fieldAt(field), indices, std::move(value));
}

auto Output::text() -> std::FILE* {
    return m_out;
}

auto Output::printLine(std::FILE* stream, std::string_view line) -> bool {
    const bool written = std::fwrite(line.data(), 1, line.size(), stream) == line.size() && std::fputc('\n', stream) != EOF;
    const bool flushed = std::fflush(stream) == 0;
    return written && flushed && std::ferror(stream) == 0;
}

auto Output::info(std::string_view message) -> void {
    if (m_verbosity != Verbosity::Quiet) {
        std::lock_guard lock(m_mutex);
        printLine(m_err, message);
    }
}

auto Output::debug(std::string_view message) -> void {
    if (m_verbosity == Verbosity::Verbose) {
        std::lock_guard lock(m_mutex);
        printLine(m_err, message);
    }
}

auto Output::warn(std::string_view message, Json details) -> void {
    std::lock_guard lock(m_mutex);
    printLine(m_err, m_tool + ": warning: " + std::string(message));
    if (m_mode == OutputMode::Json) {
        auto& warning = m_warnings.pushBack(Json::object());
        warning["message"] = std::string(message);
        warning["details"] = details.isNull() ? Json::object() : std::move(details);
    }
}

auto Output::envelope(bool ok) -> Json {
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - m_start;
    Json env = Json::object();
    env["schema"] = kEnvelopeSchema;
    env["tool"] = m_tool;
    env["ok"] = ok;
    if (ok) {
        env["result"] = m_result;
    } else {
        env["error"] = Json::object();  // filled by finishError(), keeps its position before "warnings"
    }
    env["warnings"] = m_warnings;
    env["elapsed_s"] = std::round(elapsed.count() * 1e6) / 1e6;
    return env;
}

auto Output::reportWriteFailure(int savedErrno) -> int {
    // stderr may work when stdout does not (closed pipe, full disk with stdout redirected to a file)
    const std::string reason = savedErrno != 0 ? std::strerror(savedErrno) : "write error";
    printLine(m_err, m_tool + ": error: cannot write the output to stdout: " + reason);
    return toInt(Exit::Io);
}

auto Output::finishOk() -> int {
    if (m_mode == OutputMode::Json && m_spec != nullptr && m_checkResult && !m_finished.load()) {
        const auto problems = checkResult(m_spec->resultFields(), m_action, m_result);
        if (!problems.empty()) {
            if (strictResults()) {
                Json list = Json::array();
                for (const auto& p : problems) {
                    list.pushBack(p);
                }
                Json details = Json::object();
                details["action"] = m_action;
                details["problems"] = std::move(list);
                return finishError(Error{Exit::Internal, "The result does not match the declared result fields: " + problems.front(), {}, std::move(details)});
            }
            for (const auto& p : problems) {
                warn("Result: " + p);
            }
        }
    }
    std::lock_guard lock(m_mutex);
    if (m_finished.exchange(true)) {
        return toInt(Exit::Ok);
    }
    errno = 0;
    if (m_mode == OutputMode::Json) {
        const std::string line = toString(envelope(true));
        m_finishing = true;
        if (!printLine(m_out, line)) {
            return reportWriteFailure(errno);
        }
    } else {
        // the tool printed its text output itself: check that it reached the stream
        m_finishing = true;
        if (std::fflush(m_out) != 0 || std::ferror(m_out) != 0) {
            return reportWriteFailure(errno);
        }
    }
    return toInt(Exit::Ok);
}

auto Output::finishRaw(std::string_view line) -> int {
    std::lock_guard lock(m_mutex);
    if (m_finished.exchange(true)) {
        return toInt(Exit::Ok);
    }
    m_finishing = true;
    errno = 0;
    if (!printLine(m_out, line)) {
        return reportWriteFailure(errno);
    }
    return toInt(Exit::Ok);
}

auto Output::finishError(const Error& error) -> int {
    std::lock_guard lock(m_mutex);
    if (m_finished.exchange(true)) {
        // The envelope is already out (one line on stdout); do not lose a late error silently.
        printLine(m_err, m_tool + ": error after the result was printed: " + error.message);
        return toInt(error.code);
    }
    m_finishing = true;
    if (m_mode == OutputMode::Json) {
        Json env = envelope(false);
        auto& e = env["error"];
        e["code"] = toInt(error.code);
        e["name"] = exitName(error.code);
        e["message"] = error.message;
        e["remedy"] = error.remedy.empty() ? std::string(defaultRemedy(error.code)) : error.remedy;
        e["details"] = error.details.isNull() ? Json::object() : error.details;
        errno = 0;
        if (!printLine(m_out, toString(env))) {
            // the error code stays: it says more than E_IO; the reason of the lost envelope goes to stderr
            reportWriteFailure(errno);
            printLine(m_err, m_tool + ": error: " + error.message);
        }
    } else {
        printLine(m_err, m_tool + ": error: " + error.message);
        if (!error.remedy.empty()) {
            printLine(m_err, m_tool + ": hint: " + error.remedy);
        }
    }
    return toInt(error.code);
}

auto Output::onCleanup(std::string name, std::function<void()> action) -> void {
    std::lock_guard lock(m_mutex);
    m_cleanup.emplace_back(std::move(name), std::move(action));
}

auto Output::runCleanup() -> void {
    std::vector<std::pair<std::string, std::function<void()>>> actions;
    {
        std::lock_guard lock(m_mutex);
        actions.swap(m_cleanup);
    }
    for (auto it = actions.rbegin(); it != actions.rend(); ++it) {
        std::string failure;
        try {
            it->second();
        } catch (const CliError& e) {
            failure = e.error().message;
        } catch (const std::exception& e) {
            failure = e.what();
        } catch (...) {
            failure = "unknown exception";
        }
        if (!failure.empty()) {
            Json d = Json::object();
            d["cleanup"] = it->first;
            warn("Cleanup '" + it->first + "' failed: " + failure, d);
        }
    }
}

}  // namespace rp::cli
