/**
 * @brief Exit codes and errors shared by the console tools.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/error.h"

#include <utility>

namespace rp::cli {

auto exitName(Exit code) -> const char* {
    switch (code) {
        case Exit::Ok:
            return "OK";
        case Exit::Generic:
            return "E_GENERIC";
        case Exit::Param:
            return "E_PARAM";
        case Exit::Range:
            return "E_RANGE";
        case Exit::Busy:
            return "E_BUSY";
        case Exit::Timeout:
            return "E_TIMEOUT";
        case Exit::Hw:
            return "E_HW";
        case Exit::Unsupported:
            return "E_UNSUPPORTED";
        case Exit::Incomplete:
            return "E_INCOMPLETE";
        case Exit::Internal:
            return "E_INTERNAL";
        case Exit::Io:
            return "E_IO";
        case Exit::Interrupted:
            return "E_INTERRUPTED";
    }
    return "E_UNKNOWN";
}

auto defaultRemedy(Exit code) -> const char* {
    switch (code) {
        case Exit::Ok:
            return "";
        case Exit::Generic:
            return "See the error message.";
        case Exit::Param:
            return "Check the options: run the tool with --help or --describe.";
        case Exit::Range:
            return "The value is out of range for this board model: see details.range.";
        case Exit::Busy:
            return "The device is used by another application or process: see details.owner.";
        case Exit::Timeout:
            return "The event did not happen in time: increase --timeout or check the signal.";
        case Exit::Hw:
            return "Hardware or driver error: see details.call.";
        case Exit::Unsupported:
            return "This board model does not have the function: see 'profiles --json'.";
        case Exit::Incomplete:
            return "The data is incomplete; do not use the result as a measurement.";
        case Exit::Internal:
            return "Internal error of the tool: report it to the developers.";
        case Exit::Io:
            return "The output could not be written: check that stdout is open and the disk is not full.";
        case Exit::Interrupted:
            return "Interrupted by a signal.";
    }
    return "";
}

auto toInt(Exit code) -> int {
    return static_cast<int>(code);
}

CliError::CliError(Error error) : m_error(std::move(error)) {}

auto CliError::error() const -> const Error& {
    return m_error;
}

auto CliError::what() const noexcept -> const char* {
    return m_error.message.c_str();
}

auto fail(Exit code, std::string message, Json details, std::string remedy) -> void {
    throw CliError(Error{code, std::move(message), std::move(remedy), std::move(details)});
}

}  // namespace rp::cli
