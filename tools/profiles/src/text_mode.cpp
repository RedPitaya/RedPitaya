/**
 * @brief The text mode of the profiles tool and the dispatch of both modes.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "text_mode.h"

#include <cstdio>
#include <string>
#include <vector>

#include "json_mode.h"
#include "status.h"
#include "rp-cli/error.h"
#include "rp-cli/help.h"
#include "rp_hw-profiles.h"

namespace profiles {

namespace {

// The message of a failed getter: on stdout as before (scripts read it), and now also on stderr.
auto reportFailure(rp::cli::Output& out, const char* oldStdoutText, const std::string& message, int code) -> void {
    std::fputs(oldStdoutText, out.text());
    out.info("profiles: error: " + message + " (hw-profiles code " + std::to_string(code) + ")");
}

template <typename T>
auto printValue(rp::cli::Output& out, int (*getter)(T*), const char* format, const std::string& key) -> int {
    T value{};
    const int code = getter(&value);
    if (code != RP_HP_OK) {
        reportFailure(out, "[Error]\n", "Cannot read '" + key + "' from the profile", code);
        return rp::cli::toInt(rp::cli::Exit::Hw);
    }
    if constexpr (std::is_same_v<T, float>) {
        std::fprintf(out.text(), format, static_cast<double>(value));
    } else {
        std::fprintf(out.text(), format, static_cast<int>(value));  // "%d" of the old code
    }
    return 0;
}

auto printLegacyValue(rp::cli::Output& out, const std::string& key) -> int {
    if (key == "osc_rate") {
        return printValue<uint32_t>(out, rp_HPGetBaseSpeedHz, "%d\n", key);
    }
    if (key == "gpio_p") {
        return printValue<uint8_t>(out, rp_HPGetGPIO_P_Count, "%d\n", key);
    }
    if (key == "gpio_n") {
        return printValue<uint8_t>(out, rp_HPGetGPIO_N_Count, "%d\n", key);
    }
    if (key == "fast_adc_bits") {
        return printValue<uint8_t>(out, rp_HPGetFastADCBits, "%d\n", key);
    }
    if (key == "is_dac_50ohm") {
        return printValue<bool>(out, rp_HPGetIsDAC50OhmMode, "%d\n", key);
    }
    if (key == "is_daisy_clock_sync") {
        return printValue<bool>(out, rp_HPGetIsDaisyChainClockAvailable, "%d\n", key);
    }
    if (key == "fast_adc_fs") {
        return printValue<float>(out, rp_HPGetHWADCFullScale, "%f\n", key);
    }
    if (key == "fast_dac_fs") {
        return printValue<float>(out, rp_HPGetHWDACFullScale, "%f\n", key);
    }
    if (key == "e3") {
        return printValue<bool>(out, rp_HPGetIsE3Present, "%d\n", key);
    }
    if (key == "e3_gpio") {
        return printValue<bool>(out, rp_HPGetIsE3HighSpeedGPIO, "%d\n", key);
    }
    if (key == "e3_qspi") {
        return printValue<bool>(out, rp_HPGetIsE3QSPIeMMC, "%d\n", key);
    }
    rp::cli::fail(rp::cli::Exit::Internal, "No text form for the key '" + key + "'");  // the table and this list disagree
}

}  // namespace

auto textAction(const rp::cli::ToolSpec& spec, const rp::cli::Values& values, rp::cli::Output& out) -> int {
    const std::string& action = values.action();
    if (values.actionForm().empty()) {
        // no action on the command line ("print" is only the default of the JSON mode): the help, 1
        std::fputs(rp::cli::renderHelp(spec).c_str(), out.text());
        return 1;
    }
    if (action == "print") {
        return rp_HPPrint();
    }
    if (action == "print_all") {
        return rp_HPPrintAll();
    }
    if (action == "table") {
        std::string keys = values.get<std::string>("keys");
        return rp_HPPrintPivotTable(keys.data());
    }
    if (action == "check") {
        bool valid = false;
        const int code = rp_HPGetIsValidEepromModel(&valid);
        if (code == RP_HP_OK) {
            std::fprintf(out.text(), "%d\n", valid);
        } else {
            reportFailure(out, "[ERROR] Error check mode\n", "Cannot check the model in the EEPROM", code);
        }
        return code;
    }
    if (action == "fpga") {
        const char* fpga = nullptr;
        const int code = rp_HPGetFPGAVersion(&fpga);
        if (code == RP_HP_OK) {
            std::fprintf(out.text(), "%s\n", fpga);
        } else {
            reportFailure(out, "undefined\n", "Cannot read the FPGA configuration name", code);
        }
        return code;
    }
    if (action == "name") {
        char* name = nullptr;
        const int code = rp_HPGetModelName(&name);
        if (code == RP_HP_OK) {
            std::fprintf(out.text(), "%s\n", name);
        } else {
            reportFailure(out, " [Error]\n", "Cannot read the model name", code);
        }
        return code;
    }
    if (action == "id") {
        rp_HPeModels_t model{};
        const int code = rp_HPGetModel(&model);
        if (code == RP_HP_OK) {
            std::fprintf(out.text(), "%d\n", static_cast<int>(model));
        } else {
            reportFailure(out, "-1\n", "Cannot read the board model", code);
        }
        return code;
    }
    if (action == "value") {
        return printLegacyValue(out, values.get<std::string>("key"));
    }
    if (action == "write") {
        const std::string key = values.get<std::string>("key");
        const int code = rp_HPWriteUserDefinedValue(key.c_str(), values.get<int>("value"));
        if (code != RP_HP_OK) {
            reportFailure(out, "Error write\n", "Cannot write the user-defined value '" + key + "' (run as root)", code);
        }
        return code;
    }
    if (action == "remove") {
        const std::string key = values.get<std::string>("key");
        const int code = rp_HPDeleteUserDefinedValue(key.c_str());
        if (code != RP_HP_OK) {
            reportFailure(out, "Error remove\n", "Cannot remove the user-defined value '" + key + "' (run as root)", code);
        }
        return code;
    }
    rp::cli::fail(rp::cli::Exit::Internal, "Unhandled action '" + action + "'");
}

auto dispatch(const Profiles& profiles, const rp::cli::Values& values, rp::cli::Output& out, const std::string& root) -> int {
    if (values.action() == "status") {
        return statusAction(profiles, out, root);
    }
    return out.isJson() ? jsonAction(profiles, values, out) : textAction(profiles.spec, values, out);
}

}  // namespace profiles
