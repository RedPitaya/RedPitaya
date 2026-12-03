/**
 * @brief Output of a console tool: text mode or one JSON envelope on stdout.
 *
 * In JSON mode stdout carries exactly one line, the envelope:
 *   {"schema":"rp-cli/1","tool":...,"ok":true,"result":{...},"warnings":[...],"elapsed_s":...}
 *   {"schema":"rp-cli/1","tool":...,"ok":false,"error":{...},"warnings":[...],"elapsed_s":...}
 * Everything else (messages, progress) goes to stderr. A tool must not print to stdout itself in
 * JSON mode.
 *
 * Threads: info(), debug(), warn() and finish*() may be called from several threads.
 * result() returns an unsynchronized reference: fill it from one thread.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_OUTPUT_H
#define RP_CLI_OUTPUT_H

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rp-cli/error.h"
#include "rp-cli/json.h"
#include "rp-cli/result.h"

namespace rp::cli {

inline constexpr const char* kEnvelopeSchema = "rp-cli/1";

class ToolSpec;

enum class OutputMode { Text, Json };
enum class Verbosity { Quiet, Normal, Verbose };

class Output {
   public:
    Output(std::string tool, OutputMode mode = OutputMode::Text, Verbosity verbosity = Verbosity::Normal, std::FILE* out = stdout, std::FILE* err = stderr);

    Output(const Output&) = delete;
    auto operator=(const Output&) -> Output& = delete;

    auto tool() const -> const std::string& { return m_tool; }
    auto mode() const -> OutputMode { return m_mode; }
    auto verbosity() const -> Verbosity { return m_verbosity; }
    auto isJson() const -> bool { return m_mode == OutputMode::Json; }
    auto outStream() const -> std::FILE* { return m_out; }
    auto errStream() const -> std::FILE* { return m_err; }
    auto startTime() const -> std::chrono::steady_clock::time_point { return m_start; }

    // JSON mode: the result object of the envelope. Prefer set(): a value written here directly is
    // only checked before the envelope is printed.
    auto result() -> Json&;

    // The declared fields: run(spec) binds the table and the action of the command line.
    auto bind(const ToolSpec* spec) -> void { m_spec = spec; }
    auto setAction(std::string action) -> void { m_action = std::move(action); }
    // Writes a declared field (setField): one index per "[]" of its path.
    auto set(FieldRef field, Json value) -> void;
    auto set(FieldRef field, std::initializer_list<size_t> indices, Json value) -> void;
    auto set(FieldRef field, const std::vector<size_t>& indices, Json value) -> void;
    // The result was made by the library itself (--help, --version in JSON mode): not checked.
    auto skipResultCheck() -> void { m_checkResult = false; }
    // The stream for the tool's own text output (stdout unless redirected in tests).
    auto text() -> std::FILE*;

    // stderr; suppressed in Quiet.
    auto info(std::string_view message) -> void;
    // stderr; only in Verbose.
    auto debug(std::string_view message) -> void;
    // stderr in every mode; in JSON mode also into "warnings" as {"message":..., "details":{...}}.
    auto warn(std::string_view message, Json details = Json::object()) -> void;

    // An action that puts the hardware back (stop the generator, the acquisition): run() runs them
    // when the body ends in any way - success, error, timeout, the first signal - the last added
    // first, before the envelope is printed. An exception of one becomes a warning; the next runs.
    // Not on the second signal (the process ends at once).
    auto onCleanup(std::string name, std::function<void()> action) -> void;
    // Runs the actions once (run() calls it); later calls do nothing.
    auto runCleanup() -> void;

    // JSON mode: checks the result against the declared fields of the action (bound table), then
    // prints the success envelope; a mismatch is E_INTERNAL in strict mode, warnings otherwise.
    // Text mode: checks that the tool's own output on the stdout stream was written. Returns 0, or 10 (E_IO) if stdout could not be written; the reason
    // goes to stderr then.
    auto finishOk() -> int;
    // JSON mode: prints the error envelope to stdout.
    // Text mode: "<tool>: error: <message>" and, if the error has a remedy, "<tool>: hint: <remedy>"
    // to stderr. Returns the exit code of the error.
    // Called after the output was finished, the error is still printed to stderr.
    auto finishError(const Error& error) -> int;
    // Prints one line that is not an envelope (--describe) and finishes the output; in both modes.
    // Returns 0, or 10 (E_IO) if stdout could not be written.
    auto finishRaw(std::string_view line) -> int;
    auto finished() const -> bool { return m_finished.load(); }
    // True once the final line has started to go out (read by the signal handler of run()).
    auto finishing() const -> bool { return m_finishing.load(); }

   private:
    auto envelope(bool ok) -> Json;
    // Writes the line and flushes; false if the stream reported an error.
    auto printLine(std::FILE* stream, std::string_view line) -> bool;
    auto reportWriteFailure(int savedErrno) -> int;

    std::string m_tool;
    OutputMode m_mode;
    Verbosity m_verbosity;
    std::FILE* m_out;
    std::FILE* m_err;
    std::chrono::steady_clock::time_point m_start;
    Json m_result = Json::object();
    Json m_warnings = Json::array();
    std::mutex m_mutex;
    std::atomic<bool> m_finished{false};
    std::atomic<bool> m_finishing{false};
    const ToolSpec* m_spec = nullptr;
    std::string m_action;
    bool m_checkResult = true;
    std::vector<std::pair<std::string, std::function<void()>>> m_cleanup;
};

}  // namespace rp::cli

#endif  // RP_CLI_OUTPUT_H
