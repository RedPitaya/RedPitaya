/**
 * @brief JSON mode of the profiles tool (--json).
 *
 * Every value is written through a declared field (profiles_spec.cpp): the result and its
 * description in --describe come from the same declaration, and rp-cli checks the result against it.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "json_mode.h"

#include <charconv>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "rp-cli/error.h"
#include "rp-cli/result.h"
#include "rp_hw-profiles.h"

namespace profiles {

using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::FieldRef;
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

// Writes the profile into a JSON object through the declared fields; a getter that fails leaves
// its field null and is recorded with the concrete path ("fast_adc.gain[1].hv").
class Filler {
   public:
    Filler(const rp::cli::ToolSpec& spec, Json& target, std::vector<Failure>& failures) : m_spec(spec), m_target(target), m_failures(failures) {}

    auto set(FieldRef field, std::initializer_list<size_t> indices, Json value) -> void { rp::cli::setField(m_target, m_spec.fieldAt(field), indices, std::move(value)); }

    template <typename T, typename Getter>
    auto put(FieldRef field, std::initializer_list<size_t> indices, Getter getter) -> void {
        T value{};
        const int code = getter(&value);
        if (code == RP_HP_OK) {
            set(field, indices, toJson(value));
        } else {
            set(field, indices, Json());
            m_failures.push_back({concretePath(field, indices), code});
        }
    }

    template <typename T, typename Getter>
    auto put(FieldRef field, Getter getter) -> void {
        put<T>(field, {}, getter);
    }

    auto record(FieldRef field, int code) -> void { m_failures.push_back({concretePath(field, {}), code}); }

   private:
    auto concretePath(FieldRef field, std::initializer_list<size_t> indices) const -> std::string {
        std::string path = m_spec.fieldAt(field).path;
        for (const size_t i : indices) {
            const auto pos = path.find("[]");
            if (pos == std::string::npos) {
                break;
            }
            path.replace(pos, 2, "[" + std::to_string(i) + "]");
        }
        return path;
    }

    const rp::cli::ToolSpec& m_spec;
    Json& m_target;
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

// A channel count that drives a loop: 0 if it cannot be read (the failure is recorded elsewhere).
auto count(int (*getter)(uint8_t*)) -> uint8_t {
    uint8_t n = 0;
    return getter(&n) == RP_HP_OK ? n : 0;
}

auto hpDetails(const char* call, int code) -> Json {
    Json d = Json::object();
    d["call"] = call;
    d["hp_code"] = code;
    return d;
}

}  // namespace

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

auto readProfile(const Profiles& profiles, std::vector<Failure>& failures) -> Json {
    rp_HPeModels_t model{};
    const int modelCode = rp_HPGetModel(&model);
    if (modelCode != RP_HP_OK) {
        fail(Exit::Hw, "Cannot read the board model from the EEPROM", hpDetails("rp_HPGetModel", modelCode), "Check the model in the EEPROM with 'profiles -c'.");
    }

    const ProfileFields& f = profiles.fields;
    Json p = Json::object();
    Filler fill(profiles.spec, p, failures);

    fill.set(f.modelId, {}, static_cast<int>(model));
    fill.put<char*>(f.name, rp_HPGetModelName);
    fill.put<char*>(f.eepromModel, rp_HPGetModelEEPROM);
    fill.put<bool>(f.eepromValid, rp_HPGetIsValidEepromModel);
    fill.put<char*>(f.mac, rp_HPGetModelETH_MAC_Address);
    {
        rp_HPeZynqModels_t zynq{};
        const int code = rp_HPGetZynqModel(&zynq);
        fill.set(f.zynq, {}, code == RP_HP_OK ? Json(zynqName(zynq)) : Json());
        if (code != RP_HP_OK) {
            fill.record(f.zynq, code);
        }
    }
    fill.put<uint32_t>(f.ramMb, rp_HPGetDDRSize);
    fill.put<uint32_t>(f.oscillatorHz, rp_HPGetBaseSpeedHz);
    fill.put<const char*>(f.fpgaVersion, rp_HPGetFPGAVersion);
    fill.put<const char*>(f.dtsVersion, rp_HPGetDTSVersion);

    fill.put<uint8_t>(f.adcChannels, rp_HPGetFastADCChannelsCount);
    fill.put<uint32_t>(f.adcRate, rp_HPGetBaseFastADCSpeedHz);
    fill.put<uint8_t>(f.adcBits, rp_HPGetFastADCBits);
    fill.put<bool>(f.adcSigned, rp_HPGetFastADCIsSigned);
    fill.put<float>(f.adcFullScale, rp_HPGetHWADCFullScale);
    fill.put<uint32_t>(f.adcSpectrumRate, rp_HPGetSpectrumFastADCSpeedHz);
    fill.put<uint32_t>(f.adcLowPass, rp_HPGetFastADCMaxLowPassFilterHz);
    // the input divider of the 1:1 (LV) and 1:20 (HV) modes per channel, as in "profiles -p"
    p["fast_adc"]["gain"] = Json::array();  // also when there are no channels
    for (uint8_t ch = 0, n = count(rp_HPGetFastADCChannelsCount); ch < n; ++ch) {
        fill.put<float>(f.adcGainLv, {ch}, [&](float* v) { return rp_HPGetFastADCGain(ch, RP_HP_ADC_GAIN_NORMAL, v); });
        fill.put<float>(f.adcGainHv, {ch}, [&](float* v) { return rp_HPGetFastADCGain(ch, RP_HP_ADC_GAIN_HIGH, v); });
    }
    fill.put<bool>(f.adcLvHv, rp_HPGetFastADCIsLV_HV);
    fill.put<bool>(f.adcAcDc, rp_HPGetFastADCIsAC_DC);
    fill.put<bool>(f.adcFilter, rp_HPGetFastADCIsFilterPresent);
    fill.put<bool>(f.adcSplitTrigger, rp_HPGetFastADCIsSplitTrigger);
    fill.put<bool>(f.adc16bit, rp_HPGetIsFastADC16BitMode);
    fill.put<bool>(f.adcCalibInFpga, rp_HPGetIsCalibInFPGA);

    fill.put<uint8_t>(f.dacChannels, rp_HPGetFastDACChannelsCount);
    fill.put<uint32_t>(f.dacRate, rp_HPGetBaseFastDACSpeedHz);
    fill.put<uint8_t>(f.dacBits, rp_HPGetFastDACBits);
    fill.put<bool>(f.dacSigned, rp_HPGetFastDACIsSigned);
    fill.put<float>(f.dacFullScale, rp_HPGetHWDACFullScale);
    p["fast_dac"]["out_full_scale_v"] = Json::array();
    for (uint8_t ch = 0, n = count(rp_HPGetFastDACChannelsCount); ch < n; ++ch) {
        fill.put<float>(f.dacOutFullScale, {ch}, [&](float* v) { return rp_HPGetFastDACOutFullScale(ch, v); });
    }
    fill.put<uint32_t>(f.dacLowPass, rp_HPGetFastDACMaxLowPassFilterHz);
    fill.put<uint32_t>(f.dacGenMin, rp_HPGetGenMinSpeedHz);
    fill.put<uint32_t>(f.dacGenMax, rp_HPGetGenMaxSpeedHz);
    fill.put<bool>(f.dacGainX5, rp_HPGetIsGainDACx5);
    fill.put<bool>(f.dacLoad50, rp_HPGetIsDAC50OhmMode);
    fill.put<bool>(f.dacTempProtection, rp_HPGetFastDACIsTempProtection);

    p["slow_adc"] = Json::array();
    for (uint8_t ch = 0, n = count(rp_HPGetSlowADCChannelsCount); ch < n; ++ch) {
        fill.put<uint8_t>(f.slowAdcBits, {ch}, [&](uint8_t* v) { return rp_HPGetSlowADCBits(ch, v); });
        fill.put<bool>(f.slowAdcSigned, {ch}, [&](bool* v) { return rp_HPGetSlowADCIsSigned(ch, v); });
        fill.put<float>(f.slowAdcFullScale, {ch}, [&](float* v) { return rp_HPGetSlowADCFullScale(ch, v); });
    }
    p["slow_dac"] = Json::array();
    for (uint8_t ch = 0, n = count(rp_HPGetSlowDACChannelsCount); ch < n; ++ch) {
        fill.put<uint8_t>(f.slowDacBits, {ch}, [&](uint8_t* v) { return rp_HPGetSlowDACBits(ch, v); });
        fill.put<bool>(f.slowDacSigned, {ch}, [&](bool* v) { return rp_HPGetSlowDACIsSigned(ch, v); });
        fill.put<float>(f.slowDacFullScale, {ch}, [&](float* v) { return rp_HPGetSlowDACFullScale(ch, v); });
    }

    fill.put<bool>(f.extLevel, rp_HPGetIsExternalTriggerLevelPresent);
    fill.put<float>(f.extFullScale, rp_HPGetIsExternalTriggerFullScale);
    fill.put<bool>(f.extSigned, rp_HPGetIsExternalTriggerIsSigned);
    fill.put<uint8_t>(f.gpioN, rp_HPGetGPIO_N_Count);
    fill.put<uint8_t>(f.gpioP, rp_HPGetGPIO_P_Count);
    fill.put<bool>(f.e3Present, rp_HPGetIsE3Present);
    fill.put<bool>(f.e3HsGpio, rp_HPGetIsE3HighSpeedGPIO);
    fill.put<uint32_t>(f.e3HsRate, rp_HPGetIsE3HighSpeedGPIORate);
    fill.put<bool>(f.e3Qspi, rp_HPGetIsE3QSPIeMMC);
    fill.put<bool>(f.daisy, rp_HPGetIsDaisyChainClockAvailable);
    fill.put<bool>(f.pll, rp_HPGetIsPLLControlEnable);
    fill.put<bool>(f.attenuator, rp_HPGetIsAttenuatorControllerPresent);
    fill.put<bool>(f.dma094, rp_HPGetIsDMAinv0_94);
    fill.put<bool>(f.xstreaming, rp_HPGetIsXStreamingAvailable);
    fill.put<bool>(f.fastCalibration, rp_HPGetIsCalibrationLogicPresent);

    // the user can override these; "value" is what the board uses now
    for (const auto& [key, u] : f.user) {
        uint32_t def = 0;
        const int defCode = rp_HPGetUserDefinedDefault(key.c_str(), &def);
        uint32_t set = 0;
        const bool overridden = rp_HPGetUserDefinedValue(key.c_str(), &set) == RP_HP_OK;
        fill.set(u.def, {}, defCode == RP_HP_OK ? Json(def) : Json());
        if (defCode != RP_HP_OK) {
            fill.record(u.def, defCode);
        }
        fill.set(u.overridden, {}, overridden);
        fill.set(u.value, {}, overridden ? Json(set) : (defCode == RP_HP_OK ? Json(def) : Json()));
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

// The state of a user-defined key after -w/-r, through the fields of the action.
auto writeKeyState(const Profiles& profiles, const ProfileFields::KeyState& state, const std::string& key, rp::cli::Output& out) -> void {
    std::vector<Failure> failures;
    const Json profile = readProfile(profiles, failures);
    const Json* item = findPath(profile, "user_defined." + key);
    out.set(state.key, key);
    out.set(state.value, item != nullptr ? item->at("value") : Json());
    out.set(state.def, item != nullptr ? item->at("default") : Json());
    out.set(state.overridden, item != nullptr && item->at("overridden").asBool());
}

}  // namespace

auto jsonAction(const Profiles& profiles, const rp::cli::Values& values, rp::cli::Output& out) -> int {
    const ProfileFields& f = profiles.fields;
    const std::string& action = values.action();
    if (action == "print") {
        std::vector<Failure> failures;
        out.result() = readProfile(profiles, failures);  // written through the fields above
        addFailureWarnings(out, failures);
        return 0;
    }
    if (action == "print_all" || action == "table") {
        Json details = Json::object();
        details["action"] = values.actionForm();
        fail(Exit::Param, "'" + values.actionForm() + "' has no JSON form", details, "Use --json alone (or -p --json) for the profile of this board.");
    }
    if (action == "fpga") {
        const char* fpga = nullptr;
        const int code = rp_HPGetFPGAVersion(&fpga);
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot read the FPGA configuration name", hpDetails("rp_HPGetFPGAVersion", code));
        }
        out.set(f.fpga, fpga);
        return 0;
    }
    if (action == "name") {
        char* name = nullptr;
        const int code = rp_HPGetModelName(&name);
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot read the model name", hpDetails("rp_HPGetModelName", code));
        }
        out.set(f.modelName, name);
        return 0;
    }
    if (action == "id") {
        rp_HPeModels_t model{};
        const int code = rp_HPGetModel(&model);
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot read the board model", hpDetails("rp_HPGetModel", code));
        }
        out.set(f.modelIdOnly, static_cast<int>(model));
        return 0;
    }
    if (action == "check") {
        bool valid = false;
        const int code = rp_HPGetIsValidEepromModel(&valid);
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot check the model in the EEPROM", hpDetails("rp_HPGetIsValidEepromModel", code));
        }
        out.set(f.checkValid, valid);
        return 0;
    }
    if (action == "value") {
        const std::string key = values.get<std::string>("key");
        for (const auto& k : legacyKeys()) {
            if (key == k.key) {
                std::vector<Failure> failures;
                const Json profile = readProfile(profiles, failures);
                const Json* value = findPath(profile, k.path);
                if (value == nullptr || value->isNull()) {
                    Json details = Json::object();
                    details["key"] = key;
                    details["field"] = k.path;
                    fail(Exit::Hw, "Cannot read '" + key + "' from the profile", details);
                }
                out.set(f.valueKey, key);
                out.set(f.valueValue, *value);
                return 0;
            }
        }
        fail(Exit::Internal, "No profile path for the key '" + key + "'");  // the table and legacyKeys() disagree
    }
    if (action == "write") {
        const std::string key = values.get<std::string>("key");
        const int code = rp_HPWriteUserDefinedValue(key.c_str(), values.get<int>("value"));
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot write the user-defined value", hpDetails("rp_HPWriteUserDefinedValue", code), "Run as root.");
        }
        writeKeyState(profiles, f.write, key, out);
        return 0;
    }
    if (action == "remove") {
        const std::string key = values.get<std::string>("key");
        const int code = rp_HPDeleteUserDefinedValue(key.c_str());
        if (code != RP_HP_OK) {
            fail(Exit::Hw, "Cannot remove the user-defined value", hpDetails("rp_HPDeleteUserDefinedValue", code), "Run as root.");
        }
        writeKeyState(profiles, f.remove, key, out);
        return 0;
    }
    fail(Exit::Internal, "Unhandled action '" + action + "'");
}

}  // namespace profiles
