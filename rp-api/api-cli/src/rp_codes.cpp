/**
 * @brief The error codes of librp and hw-profiles as exit codes of rp-cli.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/rp_codes.h"

#include <string>

namespace rp::cli {

namespace {

struct CodeInfo {
    int code;
    const char* name;
    const char* text;  // as rp_GetError() of librp says it
    Exit exit;
    const char* remedy;  // nullptr: the default one of the exit code
};

constexpr const char* kRoot = "Run the tool as root: it maps the FPGA registers (/dev/mem) or opens the I2C/SPI bus.";
constexpr const char* kCalib = "The calibration in the EEPROM could not be used: check it with 'calib -r', restore the factory one with 'calib -d' if needed.";

// The numbers of rp.h (rp-api/api/include); test_rp_codes compares them.
constexpr CodeInfo kRpCodes[] = {
    {1, "RP_EOED", "Failed to open EEPROM device", Exit::Hw, kRoot},
    {2, "RP_EOMD", "Failed to open memory device", Exit::Hw, kRoot},
    {3, "RP_ECMD", "Failed to close memory device", Exit::Hw, nullptr},
    {4, "RP_EMMD", "Failed to map memory device", Exit::Hw, kRoot},
    {5, "RP_EUMD", "Failed to unmap memory device", Exit::Hw, nullptr},
    {6, "RP_EOOR", "Value out of range", Exit::Range, nullptr},
    {7, "RP_ELID", "LED input direction is not valid", Exit::Param, nullptr},
    {8, "RP_EMRO", "Modifying read only field is not allowed", Exit::Param, nullptr},
    {9, "RP_EWIP", "Writing to input pin is not valid", Exit::Param, "Set the pin direction to output first."},
    {10, "RP_EPN", "Invalid pin number", Exit::Param, nullptr},
    {11, "RP_UIA", "Uninitialized input argument", Exit::Param, nullptr},
    {12, "RP_FCA", "Failed to find calibration parameters", Exit::Hw, kCalib},
    {13, "RP_RCA", "Failed to read calibration parameters", Exit::Hw, kCalib},
    {14, "RP_BTS", "Buffer too small", Exit::Internal, nullptr},
    {15, "RP_EIPV", "Invalid parameter value", Exit::Range, nullptr},
    {16, "RP_EUF", "Unsupported feature", Exit::Unsupported, nullptr},
    {17, "RP_ENN", "Data not normalized", Exit::Param, nullptr},
    {18, "RP_EFOB", "Failed to open bus", Exit::Hw, kRoot},
    {19, "RP_EFCB", "Failed to close bus", Exit::Hw, nullptr},
    {20, "RP_EABA", "Failed to acquire bus access", Exit::Hw, nullptr},
    {21, "RP_EFRB", "Failed to read from the bus", Exit::Hw, nullptr},
    {22, "RP_EFWB", "Failed to write to the bus", Exit::Hw, nullptr},
    {23, "RP_EMNC", "Extension module not connected", Exit::Hw, "Connect the extension module and try again."},
    {24, "RP_NOTS", "Command not supported", Exit::Unsupported, nullptr},
    {26, "RP_EAM", "Error allocating memory", Exit::Internal, nullptr},
    {27, "RP_EANI", "API not initialized", Exit::Internal, nullptr},
    {28, "RP_EOP", "Execution error", Exit::Hw, nullptr},
    {29, "RP_ETIM", "Interrupt wait timeout", Exit::Timeout, nullptr},
    {30, "RP_EIS", "Interrupt does not match interrupt status", Exit::Hw, nullptr},
    {31, "RP_EID", "Interrupts are disabled in the settings", Exit::Hw, nullptr},
};

constexpr const char* kProfile = "The board model could not be read: check the EEPROM with 'profiles -c' and 'profiles -i'.";

// The numbers of rp_hw-profiles.h.
constexpr CodeInfo kHpCodes[] = {
    {1, "RP_HP_EAL", "Bad alloc", Exit::Internal, nullptr},
    {2, "RP_HP_EU", "Unknown error", Exit::Hw, kProfile},
    {3, "RP_HP_ERE", "Error reading the EEPROM", Exit::Hw, kProfile},
    {4, "RP_HP_ERM", "Error reading the model", Exit::Hw, kProfile},
    {5, "RP_HP_EMU", "Model undefined", Exit::Hw, kProfile},
    {6, "RP_HP_ECI", "Wrong channel index", Exit::Param, nullptr},
};

template <size_t N>
auto find(const CodeInfo (&table)[N], int code) -> const CodeInfo* {
    for (const auto& c : table) {
        if (c.code == code) {
            return &c;
        }
    }
    return nullptr;
}

template <size_t N>
auto makeError(const CodeInfo (&table)[N], int code, std::string_view call, const char* library, const char* prefix) -> Error {
    const CodeInfo* info = find(table, code);
    Error e;
    e.code = info != nullptr ? info->exit : Exit::Hw;
    const std::string text = info != nullptr ? info->text : "Unknown error";
    e.message = std::string(call) + " failed: " + text + " (" + library + " code " + std::to_string(code) + ")";
    if (info != nullptr && info->remedy != nullptr) {
        e.remedy = info->remedy;
    }
    e.details["call"] = std::string(call);
    e.details[std::string(prefix) + "_code"] = code;
    e.details[std::string(prefix) + "_name"] = info != nullptr ? Json(info->name) : Json();
    return e;
}

}  // namespace

auto fromRp(int code, std::string_view call) -> Error {
    return makeError(kRpCodes, code, call, "librp", "rp");
}

auto fromHp(int code, std::string_view call) -> Error {
    return makeError(kHpCodes, code, call, "hw-profiles", "hp");
}

auto rpCodeName(int code) -> const char* {
    const CodeInfo* info = find(kRpCodes, code);
    return info != nullptr ? info->name : "";
}

auto hpCodeName(int code) -> const char* {
    const CodeInfo* info = find(kHpCodes, code);
    return info != nullptr ? info->name : "";
}

}  // namespace rp::cli
