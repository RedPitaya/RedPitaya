/**
 * @brief JSON mode of the profiles tool (--json).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "json_mode.h"

#include <charconv>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "rp-cli/error.h"
#include "rp_hw-profiles.h"

namespace profiles {

using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;

namespace {

// A float of the profile as the double of its shortest decimal form: 1.1f -> 1.1, not 1.100000023841858.
auto floatToDouble(float value) -> double {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer) - 1, value);
    *result.ptr = '\0';
    return std::strtod(buffer, nullptr);
}

auto toJson(bool value) -> Json {
    return Json(value);
}
auto toJson(uint8_t value) -> Json {
    return Json(static_cast<uint32_t>(value));
}
auto toJson(uint32_t value) -> Json {
    return Json(value);
}
auto toJson(float value) -> Json {
    return Json(floatToDouble(value));
}
auto toJson(char* value) -> Json {
    return Json(value);
}
auto toJson(const char* value) -> Json {
    return Json(value);
}

// Fills obj[key] from a getter "int f(T*)"; on error the field is null and recorded.
class Filler {
   public:
    explicit Filler(std::vector<Failure>& failures) : m_failures(failures) {}

    template <typename T, typename Getter>
    auto put(Json& obj, const std::string& path, const char* key, Getter getter) -> void {
        T value{};
        const int code = getter(&value);
        if (code == RP_HP_OK) {
            obj[key] = toJson(value);
        } else {
            obj[key] = nullptr;
            m_failures.push_back({path.empty() ? std::string(key) : path + "." + key, code});
        }
    }

    // Element of an array: obj is the array element object or the array itself (key == nullptr).
    template <typename T, typename Getter>
    auto push(Json& array, const std::string& path, Getter getter) -> void {
        T value{};
        const int code = getter(&value);
        if (code == RP_HP_OK) {
            array.pushBack(toJson(value));
        } else {
            array.pushBack(nullptr);
            m_failures.push_back({path + "[" + std::to_string(array.size() - 1) + "]", code});
        }
    }

    auto record(const std::string& path, int code) -> void { m_failures.push_back({path, code}); }

   private:
    std::vector<Failure>& m_failures;
};

auto zynqName(rp_HPeZynqModels_t zynq) -> const char* {
    switch (zynq) {
        case Z7010:
            return "Z7010";
        case Z7020:
            return "Z7020";
    }
    return "unknown";
}

auto readChannelCount(Filler& f, Json& obj, const std::string& path, int (*getter)(uint8_t*)) -> uint8_t {
    uint8_t count = 0;
    f.put<uint8_t>(obj, path, "channels", getter);
    if (const Json* c = obj.find("channels"); c != nullptr && !c->isNull()) {
        count = static_cast<uint8_t>(c->asUInt());
    }
    return count;
}

auto readSlow(Filler& f, Json& array, const std::string& path, uint8_t count, int (*isSigned)(uint8_t, bool*), int (*bits)(uint8_t, uint8_t*),
              int (*fullScale)(uint8_t, float*)) -> void {
    for (uint8_t ch = 0; ch < count; ++ch) {
        auto& item = array.pushBack(Json::object());
        const std::string p = path + "[" + std::to_string(ch) + "]";
        f.put<uint8_t>(item, p, "bits", [&](uint8_t* v) { return bits(ch, v); });
        f.put<bool>(item, p, "signed", [&](bool* v) { return isSigned(ch, v); });
        f.put<float>(item, p, "full_scale_v", [&](float* v) { return fullScale(ch, v); });
    }
}

auto hpDetails(const char* call, int code) -> Json {
    Json d = Json::object();
    d["call"] = call;
    d["hp_code"] = code;
    return d;
}

}  // namespace

auto legacyKeys() -> const std::vector<LegacyKey>& {
    static const std::vector<LegacyKey> keys = {
        {"osc_rate", "board.oscillator_hz"},
        {"fast_adc_bits", "fast_adc.bits"},
        {"fast_adc_fs", "fast_adc.full_scale_v"},
        {"fast_dac_fs", "fast_dac.full_scale_v"},
        {"is_dac_50ohm", "fast_dac.load_50ohm"},
        {"is_daisy_clock_sync", "features.daisy_clock_sync"},
        {"gpio_n", "gpio.n"},
        {"gpio_p", "gpio.p"},
        {"e3", "e3.present"},
        {"e3_gpio", "e3.high_speed_gpio"},
        {"e3_qspi", "e3.qspi_emmc"},
    };
    return keys;
}

auto userKeys() -> const std::vector<std::string>& {
    static const std::vector<std::string> keys = {"fast_adc_rate", "fast_dac_rate", "spec_max_rate", "adc_low_pass", "dac_low_pass", "gen_min_speed", "gen_max_speed"};
    return keys;
}

auto findPath(const Json& root, const std::string& path) -> const Json* {
    const Json* node = &root;
    size_t start = 0;
    while (node != nullptr && start <= path.size()) {
        const size_t dot = path.find('.', start);
        const std::string part = path.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        node = node->find(part);
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    return node;
}

auto readProfile(std::vector<Failure>& failures) -> Json {
    rp_HPeModels_t model{};
    const int modelCode = rp_HPGetModel(&model);
    if (modelCode != RP_HP_OK) {
        fail(Exit::Hw, "Cannot read the board model from the EEPROM", hpDetails("rp_HPGetModel", modelCode), "Check the model in the EEPROM with 'profiles -c'.");
    }

    Filler f(failures);
    Json p = Json::object();

    auto& board = p["board"];
    board["model_id"] = static_cast<int>(model);
    f.put<char*>(board, "board", "name", rp_HPGetModelName);
    f.put<char*>(board, "board", "eeprom_model", rp_HPGetModelEEPROM);
    f.put<bool>(board, "board", "eeprom_valid", rp_HPGetIsValidEepromModel);
    f.put<char*>(board, "board", "mac", rp_HPGetModelETH_MAC_Address);
    {
        rp_HPeZynqModels_t zynq{};
        const int code = rp_HPGetZynqModel(&zynq);
        if (code == RP_HP_OK) {
            board["zynq"] = zynqName(zynq);
        } else {
            board["zynq"] = nullptr;
            f.record("board.zynq", code);
        }
    }
    f.put<uint32_t>(board, "board", "ram_mb", rp_HPGetDDRSize);
    f.put<uint32_t>(board, "board", "oscillator_hz", rp_HPGetBaseSpeedHz);

    auto& fpga = p["fpga"];
    f.put<const char*>(fpga, "fpga", "version", rp_HPGetFPGAVersion);
    f.put<const char*>(fpga, "fpga", "dts_version", rp_HPGetDTSVersion);

    auto& adc = p["fast_adc"];
    const uint8_t adcChannels = readChannelCount(f, adc, "fast_adc", rp_HPGetFastADCChannelsCount);
    f.put<uint32_t>(adc, "fast_adc", "rate_hz", rp_HPGetBaseFastADCSpeedHz);
    f.put<uint8_t>(adc, "fast_adc", "bits", rp_HPGetFastADCBits);
    f.put<bool>(adc, "fast_adc", "signed", rp_HPGetFastADCIsSigned);
    f.put<float>(adc, "fast_adc", "full_scale_v", rp_HPGetHWADCFullScale);
    f.put<uint32_t>(adc, "fast_adc", "spectrum_rate_hz", rp_HPGetSpectrumFastADCSpeedHz);
    f.put<uint32_t>(adc, "fast_adc", "low_pass_hz", rp_HPGetFastADCMaxLowPassFilterHz);
    // the input divider of the 1:1 (LV) and 1:20 (HV) modes per channel, as in "profiles -p"
    auto& gain = adc["gain"];
    gain = Json::array();
    for (uint8_t ch = 0; ch < adcChannels; ++ch) {
        auto& item = gain.pushBack(Json::object());
        const std::string path = "fast_adc.gain[" + std::to_string(ch) + "]";
        f.put<float>(item, path, "lv", [&](float* v) { return rp_HPGetFastADCGain(ch, RP_HP_ADC_GAIN_NORMAL, v); });
        f.put<float>(item, path, "hv", [&](float* v) { return rp_HPGetFastADCGain(ch, RP_HP_ADC_GAIN_HIGH, v); });
    }
    f.put<bool>(adc, "fast_adc", "lv_hv", rp_HPGetFastADCIsLV_HV);
    f.put<bool>(adc, "fast_adc", "ac_dc", rp_HPGetFastADCIsAC_DC);
    f.put<bool>(adc, "fast_adc", "filter", rp_HPGetFastADCIsFilterPresent);
    f.put<bool>(adc, "fast_adc", "split_trigger", rp_HPGetFastADCIsSplitTrigger);
    f.put<bool>(adc, "fast_adc", "mode_16bit", rp_HPGetIsFastADC16BitMode);
    f.put<bool>(adc, "fast_adc", "calib_in_fpga", rp_HPGetIsCalibInFPGA);

    auto& dac = p["fast_dac"];
    const uint8_t dacChannels = readChannelCount(f, dac, "fast_dac", rp_HPGetFastDACChannelsCount);
    f.put<uint32_t>(dac, "fast_dac", "rate_hz", rp_HPGetBaseFastDACSpeedHz);
    f.put<uint8_t>(dac, "fast_dac", "bits", rp_HPGetFastDACBits);
    f.put<bool>(dac, "fast_dac", "signed", rp_HPGetFastDACIsSigned);
    f.put<float>(dac, "fast_dac", "full_scale_v", rp_HPGetHWDACFullScale);
    auto& outFs = dac["out_full_scale_v"];
    outFs = Json::array();
    for (uint8_t ch = 0; ch < dacChannels; ++ch) {
        f.push<float>(outFs, "fast_dac.out_full_scale_v", [&](float* v) { return rp_HPGetFastDACOutFullScale(ch, v); });
    }
    f.put<uint32_t>(dac, "fast_dac", "low_pass_hz", rp_HPGetFastDACMaxLowPassFilterHz);
    f.put<uint32_t>(dac, "fast_dac", "gen_min_hz", rp_HPGetGenMinSpeedHz);
    f.put<uint32_t>(dac, "fast_dac", "gen_max_hz", rp_HPGetGenMaxSpeedHz);
    f.put<bool>(dac, "fast_dac", "gain_x5", rp_HPGetIsGainDACx5);
    f.put<bool>(dac, "fast_dac", "load_50ohm", rp_HPGetIsDAC50OhmMode);
    f.put<bool>(dac, "fast_dac", "temp_protection", rp_HPGetFastDACIsTempProtection);

    {
        Json tmp = Json::object();
        const uint8_t n = readChannelCount(f, tmp, "slow_adc", rp_HPGetSlowADCChannelsCount);
        auto& slowAdc = p["slow_adc"];
        slowAdc = Json::array();
        readSlow(f, slowAdc, "slow_adc", n, rp_HPGetSlowADCIsSigned, rp_HPGetSlowADCBits, rp_HPGetSlowADCFullScale);
    }
    {
        Json tmp = Json::object();
        const uint8_t n = readChannelCount(f, tmp, "slow_dac", rp_HPGetSlowDACChannelsCount);
        auto& slowDac = p["slow_dac"];
        slowDac = Json::array();
        readSlow(f, slowDac, "slow_dac", n, rp_HPGetSlowDACIsSigned, rp_HPGetSlowDACBits, rp_HPGetSlowDACFullScale);
    }

    auto& ext = p["ext_trigger"];
    f.put<bool>(ext, "ext_trigger", "level_adjustable", rp_HPGetIsExternalTriggerLevelPresent);
    f.put<float>(ext, "ext_trigger", "full_scale_v", rp_HPGetIsExternalTriggerFullScale);
    f.put<bool>(ext, "ext_trigger", "signed", rp_HPGetIsExternalTriggerIsSigned);

    auto& gpio = p["gpio"];
    f.put<uint8_t>(gpio, "gpio", "n", rp_HPGetGPIO_N_Count);
    f.put<uint8_t>(gpio, "gpio", "p", rp_HPGetGPIO_P_Count);

    auto& e3 = p["e3"];
    f.put<bool>(e3, "e3", "present", rp_HPGetIsE3Present);
    f.put<bool>(e3, "e3", "high_speed_gpio", rp_HPGetIsE3HighSpeedGPIO);
    f.put<uint32_t>(e3, "e3", "high_speed_gpio_rate_hz", rp_HPGetIsE3HighSpeedGPIORate);
    f.put<bool>(e3, "e3", "qspi_emmc", rp_HPGetIsE3QSPIeMMC);

    auto& features = p["features"];
    f.put<bool>(features, "features", "daisy_clock_sync", rp_HPGetIsDaisyChainClockAvailable);
    f.put<bool>(features, "features", "pll_control", rp_HPGetIsPLLControlEnable);
    f.put<bool>(features, "features", "attenuator_controller", rp_HPGetIsAttenuatorControllerPresent);
    f.put<bool>(features, "features", "dma_v0_94", rp_HPGetIsDMAinv0_94);
    f.put<bool>(features, "features", "xstreaming", rp_HPGetIsXStreamingAvailable);
    f.put<bool>(features, "features", "fast_calibration", rp_HPGetIsCalibrationLogicPresent);

    // the user can override these; "value" is what the board uses now
    auto& user = p["user_defined"];
    user = Json::object();
    for (const auto& key : userKeys()) {
        auto& item = user[key];
        uint32_t def = 0;
        const int defCode = rp_HPGetUserDefinedDefault(key.c_str(), &def);
        uint32_t set = 0;
        const bool overridden = rp_HPGetUserDefinedValue(key.c_str(), &set) == RP_HP_OK;
        if (defCode == RP_HP_OK) {
            item["default"] = def;
        } else {
            item["default"] = nullptr;
            f.record("user_defined." + key + ".default", defCode);
        }
        item["overridden"] = overridden;
        if (overridden) {
            item["value"] = set;
        } else {
            item["value"] = defCode == RP_HP_OK ? Json(def) : Json(nullptr);
        }
    }
    return p;
}

namespace {

auto addFailureWarnings(rp::cli::Output& out, const std::vector<Failure>& failures) -> void {
    for (const auto& failure : failures) {
        Json details = Json::object();
        details["field"] = failure.field;
        details["hp_code"] = failure.hpCode;
        out.warn("Cannot read " + failure.field + " from the profile", details);
    }
}

auto allowedKeys(const std::vector<std::string>& keys) -> Json {
    Json list = Json::array();
    for (const auto& key : keys) {
        list.pushBack(key);
    }
    return list;
}

auto legacyKeyNames() -> std::vector<std::string> {
    std::vector<std::string> names;
    for (const auto& k : legacyKeys()) {
        names.emplace_back(k.key);
    }
    return names;
}

auto requireUserKey(const std::string& key) -> void {
    for (const auto& k : userKeys()) {
        if (k == key) {
            return;
        }
    }
    Json details = Json::object();
    details["key"] = key;
    details["allowed"] = allowedKeys(userKeys());
    fail(Exit::Param, "Unknown user-defined key '" + key + "'", details);
}

auto requireArgs(int argc, int needed, const char* action, const char* usage) -> void {
    if (argc < needed) {
        Json details = Json::object();
        details["action"] = action;
        fail(Exit::Param, std::string("Missing arguments of ") + action, details, std::string("Usage: profiles ") + usage);
    }
}

// The state of a user-defined key after -w/-r.
auto userValue(const std::string& key) -> Json {
    std::vector<Failure> failures;
    Json profile = readProfile(failures);
    const Json* item = findPath(profile, "user_defined." + key);
    Json result = Json::object();
    result["key"] = key;
    if (item != nullptr) {
        result["value"] = item->at("value");
        result["default"] = item->at("default");
        result["overridden"] = item->at("overridden");
    }
    return result;
}

}  // namespace

auto jsonMain(int argc, char** argv, rp::cli::Output& out) -> int {
    const std::string action = argc >= 2 ? argv[1] : "-p";

    if (action == "-p") {
        if (argc > 2) {
            fail(Exit::Param, "Too many arguments for -p");
        }
        std::vector<Failure> failures;
        out.result() = readProfile(failures);
        addFailureWarnings(out, failures);
        return 0;
    }
    if (action == "-pa" || action == "-t") {
        Json details = Json::object();
        details["action"] = action;
        fail(Exit::Param, "'" + action + "' has no JSON form", details, "Use --json alone (or -p --json) for the profile of this board.");
    }
    if (action == "-f" || action == "-n" || action == "-i" || action == "-c") {
        if (argc > 2) {
            fail(Exit::Param, "Too many arguments for " + action);
        }
        if (action == "-f") {
            const char* fpga = nullptr;
            const int code = rp_HPGetFPGAVersion(&fpga);
            if (code != RP_HP_OK) {
                fail(Exit::Hw, "Cannot read the FPGA configuration name", hpDetails("rp_HPGetFPGAVersion", code));
            }
            out.result()["fpga"] = fpga;
        } else if (action == "-n") {
            char* name = nullptr;
            const int code = rp_HPGetModelName(&name);
            if (code != RP_HP_OK) {
                fail(Exit::Hw, "Cannot read the model name", hpDetails("rp_HPGetModelName", code));
            }
            out.result()["name"] = name;
        } else if (action == "-i") {
            rp_HPeModels_t model{};
            const int code = rp_HPGetModel(&model);
            if (code != RP_HP_OK) {
                fail(Exit::Hw, "Cannot read the board model", hpDetails("rp_HPGetModel", code));
            }
            out.result()["model_id"] = static_cast<int>(model);
        } else {
            bool valid = false;
            const int code = rp_HPGetIsValidEepromModel(&valid);
            if (code != RP_HP_OK) {
                fail(Exit::Hw, "Cannot check the model in the EEPROM", hpDetails("rp_HPGetIsValidEepromModel", code));
            }
            out.result()["eeprom_valid"] = valid;
        }
        return 0;
    }
    if (action == "-v") {
        requireArgs(argc, 3, "-v", "-v KEY --json");
        const std::string key = argv[2];
        for (const auto& k : legacyKeys()) {
            if (key == k.key) {
                std::vector<Failure> failures;
                const Json profile = readProfile(failures);
                const Json* value = findPath(profile, k.path);
                if (value == nullptr || value->isNull()) {
                    Json details = Json::object();
                    details["key"] = key;
                    details["field"] = k.path;
                    fail(Exit::Hw, "Cannot read '" + key + "' from the profile", details);
                }
                out.result()["key"] = key;
                out.result()["value"] = *value;
                return 0;
            }
        }
        Json details = Json::object();
        details["key"] = key;
        details["allowed"] = allowedKeys(legacyKeyNames());
        fail(Exit::Param, "Unknown key '" + key + "'", details);
    }
    if (action == "-w") {
        requireArgs(argc, 4, "-w", "-w KEY VALUE --json");
        const std::string key = argv[2];
        requireUserKey(key);
        const std::string_view text = argv[3];
        int value = 0;
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() || value <= 0) {
            Json details = Json::object();
            details["key"] = key;
            details["value"] = std::string(text);
            fail(Exit::Param, "The value must be a positive integer", details);
        }
        const int code = rp_HPWriteUserDefinedValue(key.c_str(), value);
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot write the user-defined value", hpDetails("rp_HPWriteUserDefinedValue", code), "Run as root.");
        }
        out.result() = userValue(key);
        return 0;
    }
    if (action == "-r") {
        requireArgs(argc, 3, "-r", "-r KEY --json");
        const std::string key = argv[2];
        requireUserKey(key);
        const int code = rp_HPDeleteUserDefinedValue(key.c_str());
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot remove the user-defined value", hpDetails("rp_HPDeleteUserDefinedValue", code), "Run as root.");
        }
        out.result() = userValue(key);
        return 0;
    }
    Json details = Json::object();
    details["action"] = action;
    details["allowed"] = allowedKeys({"-p", "-f", "-n", "-i", "-c", "-v KEY", "-w KEY VALUE", "-r KEY"});
    fail(Exit::Param, "Unknown action '" + action + "'", details);
}

}  // namespace profiles
