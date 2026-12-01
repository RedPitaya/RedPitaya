/**
 * @brief The error codes of librp (RP_E*) and hw-profiles (RP_HP_E*) as exit codes of rp-cli.
 *
 *   RP_CLI_TRY(rp_GenFreq(RP_CH_1, freq));          // CliError with E_RANGE for RP_EOOR
 *   RP_CLI_TRY_HP(rp_HPGetFastADCBits(&bits));
 *
 * details: {"call": "rp_GenFreq(RP_CH_1, freq)", "rp_code": 6, "rp_name": "RP_EOOR"}
 * (hw-profiles: "hp_code", "hp_name"). The headers of librp are not needed: the table keeps the
 * numbers, a unit test compares them with rp.h.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_RP_CODES_H
#define RP_CLI_RP_CODES_H

#include <string_view>

#include "rp-cli/error.h"

namespace rp::cli {

// The error for a librp code other than RP_OK (0); `call`: the expression or function name.
auto fromRp(int code, std::string_view call) -> Error;
// The same for hw-profiles.
auto fromHp(int code, std::string_view call) -> Error;
// "RP_EOOR", "RP_HP_EU"; "" for an unknown code.
auto rpCodeName(int code) -> const char*;
auto hpCodeName(int code) -> const char*;

}  // namespace rp::cli

#define RP_CLI_TRY(expr)                                                    \
    do {                                                                    \
        const int rp_cli_code_ = (expr);                                    \
        if (rp_cli_code_ != 0) {                                            \
            throw ::rp::cli::CliError(::rp::cli::fromRp(rp_cli_code_, #expr)); \
        }                                                                   \
    } while (0)

#define RP_CLI_TRY_HP(expr)                                                 \
    do {                                                                    \
        const int rp_cli_code_ = (expr);                                    \
        if (rp_cli_code_ != 0) {                                            \
            throw ::rp::cli::CliError(::rp::cli::fromHp(rp_cli_code_, #expr)); \
        }                                                                   \
    } while (0)

#endif  // RP_CLI_RP_CODES_H
