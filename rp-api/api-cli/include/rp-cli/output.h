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
#include <mutex>
#include <string>
#include <string_view>

#include "rp-cli/error.h"
#include "rp-cli/json.h"

namespace rp::cli {

inline constexpr const char* kEnvelopeSchema = "rp-cli/1";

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

    // JSON mode: the result object of the envelope.
    auto result() -> Json&;
    // The stream for the tool's own text output (stdout unless redirected in tests).
    auto text() -> std::FILE*;

    // stderr; suppressed in Quiet.
    auto info(std::string_view message) -> void;
    // stderr; only in Verbose.
    auto debug(std::string_view message) -> void;
    // stderr in every mode; in JSON mode also into "warnings" as {"message":..., "details":{...}}.
    auto warn(std::string_view message, Json details = Json::object()) -> void;

    // JSON mode: prints the success envelope. Text mode: checks that the tool's own output on the
    // stdout stream was written. Returns 0, or 10 (E_IO) if stdout could not be written; the reason
    // goes to stderr then.
    auto finishOk() -> int;
    // JSON mode: prints the error envelope to stdout.
    // Text mode: "<tool>: error: <message>" and, if the error has a remedy, "<tool>: hint: <remedy>"
    // to stderr. Returns the exit code of the error.
    // Called after the output was finished, the error is still printed to stderr.
    auto finishError(const Error& error) -> int;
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
};

}  // namespace rp::cli

#endif  // RP_CLI_OUTPUT_H
