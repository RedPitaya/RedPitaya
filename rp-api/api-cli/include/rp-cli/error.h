/**
 * @brief Exit codes and errors shared by the console tools.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_ERROR_H
#define RP_CLI_ERROR_H

#include <exception>
#include <string>

#include "rp-cli/json.h"

namespace rp::cli {

// Process exit codes. 1 stays the unclassified error of the old code paths.
// Io: the result could not be written (stdout closed, disk full); 130: SIGINT or SIGTERM.
enum class Exit : int { Ok = 0, Generic = 1, Param = 2, Range = 3, Busy = 4, Timeout = 5, Hw = 6, Unsupported = 7, Incomplete = 8, Internal = 9, Io = 10, Interrupted = 130 };

// "OK", "E_GENERIC", "E_PARAM", ...
auto exitName(Exit code) -> const char*;
// What the user (or an agent) should do, in general terms; a tool may give a precise one.
auto defaultRemedy(Exit code) -> const char*;
auto toInt(Exit code) -> int;

struct Error {
    Exit code = Exit::Generic;
    std::string message;            // what happened, one sentence
    std::string remedy;             // what to do; defaultRemedy(code) is used if empty
    Json details = Json::object();  // machine-readable context: option, value, range, call...
};

class CliError : public std::exception {
   public:
    explicit CliError(Error error);
    auto error() const -> const Error&;
    auto what() const noexcept -> const char* override;

   private:
    Error m_error;
};

// Throws CliError.
[[noreturn]] auto fail(Exit code, std::string message, Json details = Json::object(), std::string remedy = {}) -> void;

}  // namespace rp::cli

#endif  // RP_CLI_ERROR_H
