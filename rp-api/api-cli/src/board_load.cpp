/**
 * @brief Reading the board context from hw-profiles and the version files of the board.
 *
 * The only part of rp-cli-board that calls hw-profiles; the tool links rp-hw-profiles.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <string>

#include "rp-cli/board.h"
#include "rp-cli/rp_codes.h"
#include "rp_hw-profiles.h"

namespace rp::cli::board {

namespace {

// Calls a getter; the first failing one ends the read with its error.
struct Reader {
    template <typename T>
    void operator()(const char* name, int (*getter)(T*), T& to) const {
        if (const int code = getter(&to); code != RP_HP_OK) {
            throw CliError(fromHp(code, name));
        }
    }
    template <typename T>
    void operator()(const char* name, int (*getter)(uint8_t, T*), uint8_t channel, T& to) const {
        if (const int code = getter(channel, &to); code != RP_HP_OK) {
            throw CliError(fromHp(code, std::string(name) + "(" + std::to_string(channel) + ")"));
        }
    }
};

auto readFacts() -> BoardFacts {
    const Reader read;
    BoardFacts f;
    rp_HPeModels_t model{};
    read("rp_HPGetModel", rp_HPGetModel, model);
    f.modelId = static_cast<int>(model);
    char* name = nullptr;
    read("rp_HPGetModelName", rp_HPGetModelName, name);
    f.modelName = name != nullptr ? name : "";

    read("rp_HPGetBaseFastADCSpeedHz", rp_HPGetBaseFastADCSpeedHz, f.adcRateHz);
    read("rp_HPGetFastADCChannelsCount", rp_HPGetFastADCChannelsCount, f.adcChannels);
    read("rp_HPGetFastADCBits", rp_HPGetFastADCBits, f.adcBits);
    read("rp_HPGetHWADCFullScale", rp_HPGetHWADCFullScale, f.adcFullScaleV);
    for (uint8_t ch = 0; ch < f.adcChannels && ch < kMaxChannels; ++ch) {
        if (const int code = rp_HPGetFastADCGain(ch, RP_HP_ADC_GAIN_NORMAL, &f.adcGainLv[ch]); code != RP_HP_OK) {
            throw CliError(fromHp(code, "rp_HPGetFastADCGain(" + std::to_string(ch) + ", NORMAL)"));
        }
        if (const int code = rp_HPGetFastADCGain(ch, RP_HP_ADC_GAIN_HIGH, &f.adcGainHv[ch]); code != RP_HP_OK) {
            throw CliError(fromHp(code, "rp_HPGetFastADCGain(" + std::to_string(ch) + ", HIGH)"));
        }
    }
    read("rp_HPGetFastADCIsLV_HV", rp_HPGetFastADCIsLV_HV, f.adcLvHv);
    read("rp_HPGetFastADCIsAC_DC", rp_HPGetFastADCIsAC_DC, f.adcAcDc);
    read("rp_HPGetFastADCIsSplitTrigger", rp_HPGetFastADCIsSplitTrigger, f.adcSplitTrigger);
    read("rp_HPGetIsFastADC16BitMode", rp_HPGetIsFastADC16BitMode, f.adc16BitMode);

    read("rp_HPIsFastDAC_Present", rp_HPIsFastDAC_Present, f.dacPresent);
    read("rp_HPGetBaseFastDACSpeedHz", rp_HPGetBaseFastDACSpeedHz, f.dacRateHz);
    read("rp_HPGetFastDACChannelsCount", rp_HPGetFastDACChannelsCount, f.dacChannels);
    for (uint8_t ch = 0; ch < f.dacChannels && ch < kMaxChannels; ++ch) {
        read("rp_HPGetFastDACOutFullScale", rp_HPGetFastDACOutFullScale, ch, f.dacOutFullScaleV[ch]);
    }
    read("rp_HPGetIsGainDACx5", rp_HPGetIsGainDACx5, f.dacGainX5);
    read("rp_HPGetIsDAC50OhmMode", rp_HPGetIsDAC50OhmMode, f.dacLoad50Ohm);
    read("rp_HPGetGenMinSpeedHz", rp_HPGetGenMinSpeedHz, f.genMinHz);
    read("rp_HPGetGenMaxSpeedHz", rp_HPGetGenMaxSpeedHz, f.genMaxHz);

    read("rp_HPGetIsExternalTriggerLevelPresent", rp_HPGetIsExternalTriggerLevelPresent, f.extTriggerLevel);
    read("rp_HPGetIsExternalTriggerFullScale", rp_HPGetIsExternalTriggerFullScale, f.extTriggerFullScaleV);
    read("rp_HPGetIsExternalTriggerIsSigned", rp_HPGetIsExternalTriggerIsSigned, f.extTriggerSigned);

    read("rp_HPGetSlowADCChannelsCount", rp_HPGetSlowADCChannelsCount, f.slowAdcChannels);
    for (uint8_t ch = 0; ch < f.slowAdcChannels && ch < kMaxChannels; ++ch) {
        read("rp_HPGetSlowADCFullScale", rp_HPGetSlowADCFullScale, ch, f.slowAdcFullScaleV[ch]);
    }
    read("rp_HPGetSlowDACChannelsCount", rp_HPGetSlowDACChannelsCount, f.slowDacChannels);
    for (uint8_t ch = 0; ch < f.slowDacChannels && ch < kMaxChannels; ++ch) {
        read("rp_HPGetSlowDACFullScale", rp_HPGetSlowDACFullScale, ch, f.slowDacFullScaleV[ch]);
        read("rp_HPGetSlowDACIsSigned", rp_HPGetSlowDACIsSigned, ch, f.slowDacSigned[ch]);
    }

    read("rp_HPGetGPIO_P_Count", rp_HPGetGPIO_P_Count, f.gpioP);
    read("rp_HPGetGPIO_N_Count", rp_HPGetGPIO_N_Count, f.gpioN);

    read("rp_HPGetIsDaisyChainClockAvailable", rp_HPGetIsDaisyChainClockAvailable, f.daisyClock);
    read("rp_HPGetIsPLLControlEnable", rp_HPGetIsPLLControlEnable, f.pllControl);
    read("rp_HPGetIsE3Present", rp_HPGetIsE3Present, f.e3);
    read("rp_HPGetIsE3HighSpeedGPIO", rp_HPGetIsE3HighSpeedGPIO, f.e3HighSpeedGpio);
    read("rp_HPGetIsE3QSPIeMMC", rp_HPGetIsE3QSPIeMMC, f.e3QspiEmmc);
    read("rp_HPGetIsXStreamingAvailable", rp_HPGetIsXStreamingAvailable, f.xStreaming);
    read("rp_HPGetIsCalibInFPGA", rp_HPGetIsCalibInFPGA, f.calibInFpga);
    return f;
}

}  // namespace

auto Context::fromBoard() -> Context {
    try {
        return fromFacts(readFacts());
    } catch (const CliError& e) {
        return unavailable(e.error());
    }
}

auto Context::forModel(int id) -> Context {
    if (modelEnumName(id).empty()) {
        Json d = Json::object();
        d["model_id"] = id;
        return unavailable(Error{Exit::Param, "Unknown board model id " + std::to_string(id), {}, d});
    }
    if (const int code = rp_HPSetModelOverride(static_cast<rp_HPeModels_t>(id)); code != RP_HP_OK) {
        return unavailable(fromHp(code, "rp_HPSetModelOverride(" + std::to_string(id) + ")"));
    }
    // cleared on every way out, also when a getter fails
    struct Clear {
        ~Clear() { rp_HPClearModelOverride(); }
    } clear;
    return fromBoard();
}

auto versions() -> Versions {
    Versions v = versionsFrom("/opt/redpitaya/version.txt", "/root/.version");
    const char* text = nullptr;
    if (rp_HPGetFPGAVersion(&text) == RP_HP_OK && text != nullptr) {
        v.fpga = text;
    }
    text = nullptr;
    if (rp_HPGetDTSVersion(&text) == RP_HP_OK && text != nullptr) {
        v.dts = text;
    }
    return v;
}

}  // namespace rp::cli::board
