/**
 * @brief Fake hardware-profiles library for the unit tests on the build host (rp-cli-board, profiles).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "hw_profiles_fake.h"

#include <cstdio>

#include "rp_hw-profiles.h"

namespace fake {

auto state() -> State& {
    static State s;
    return s;
}

auto reset() -> void {
    state() = State{};
}

}  // namespace fake

namespace {

auto fails(const char* name) -> bool {
    return fake::state().failing.count(name) > 0;
}

}  // namespace

// A getter that returns a constant unless it is set to fail.
#define FAKE_GETTER(name, type, value) \
    int name(type* out) {              \
        if (fails(#name)) {            \
            return RP_HP_EU;           \
        }                              \
        *out = (value);                \
        return RP_HP_OK;               \
    }

// A getter with a channel argument; channels beyond count fail with RP_HP_ECI.
#define FAKE_CHANNEL_GETTER(name, type, count, value) \
    int name(uint8_t channel, type* out) {            \
        if (fails(#name)) {                           \
            return RP_HP_EU;                          \
        }                                             \
        if (channel >= (count)) {                     \
            return RP_HP_ECI;                         \
        }                                             \
        *out = (value);                               \
        return RP_HP_OK;                              \
    }

static char g_name[] = "STEMlab 125-14 v1.1";
static char g_eeprom[] = "STEM_125-14_v1.1";
static char g_mac[] = "00:26:32:f0:00:01";

int rp_HPGetModel(rp_HPeModels_t* out) {
    if (fake::state().modelError != 0) {
        return fake::state().modelError;
    }
    if (fails("rp_HPGetModel")) {
        return RP_HP_ERM;
    }
    *out = fake::state().modelOverride >= 0 ? static_cast<rp_HPeModels_t>(fake::state().modelOverride) : STEM_125_14_v1_1;
    return RP_HP_OK;
}
int rp_HPSetModelOverride(rp_HPeModels_t model) {
    if (static_cast<int>(model) < 0 || static_cast<int>(model) >= static_cast<int>(STEM_MODEL_COUNT)) {
        return RP_HP_EMU;
    }
    fake::state().modelOverride = model;
    ++fake::state().overrideCalls;
    return RP_HP_OK;
}
int rp_HPClearModelOverride() {
    fake::state().modelOverride = -1;
    ++fake::state().overrideCalls;
    return RP_HP_OK;
}

FAKE_GETTER(rp_HPGetModelName, char*, g_name)
FAKE_GETTER(rp_HPGetModelEEPROM, char*, g_eeprom)
FAKE_GETTER(rp_HPGetModelETH_MAC_Address, char*, g_mac)
FAKE_GETTER(rp_HPGetIsValidEepromModel, bool, true)
FAKE_GETTER(rp_HPGetZynqModel, rp_HPeZynqModels_t, Z7010)
FAKE_GETTER(rp_HPGetDDRSize, uint32_t, 512)
FAKE_GETTER(rp_HPGetBaseSpeedHz, uint32_t, 125000000)
FAKE_GETTER(rp_HPGetFPGAVersion, const char*, "z10_125")
FAKE_GETTER(rp_HPGetDTSVersion, const char*, "z10_125")

FAKE_GETTER(rp_HPGetFastADCChannelsCount, uint8_t, 2)
FAKE_GETTER(rp_HPGetBaseFastADCSpeedHz, uint32_t, 125000000)
FAKE_GETTER(rp_HPGetFastADCBits, uint8_t, 14)
FAKE_GETTER(rp_HPGetFastADCIsSigned, bool, true)
FAKE_GETTER(rp_HPGetHWADCFullScale, float, 1.0f)
FAKE_GETTER(rp_HPGetSpectrumFastADCSpeedHz, uint32_t, 125000000)
FAKE_GETTER(rp_HPGetFastADCMaxLowPassFilterHz, uint32_t, 60000000)
FAKE_GETTER(rp_HPGetFastADCIsLV_HV, bool, true)
FAKE_GETTER(rp_HPGetFastADCIsAC_DC, bool, false)
FAKE_GETTER(rp_HPGetFastADCIsFilterPresent, bool, true)
FAKE_GETTER(rp_HPGetFastADCIsSplitTrigger, bool, false)
FAKE_GETTER(rp_HPGetIsFastADC16BitMode, bool, false)
FAKE_GETTER(rp_HPGetIsCalibInFPGA, bool, false)

int rp_HPGetFastADCGain(uint8_t channel, rp_HPADCGainMode_t mode, float* out) {
    if (fails("rp_HPGetFastADCGain")) {
        return RP_HP_EU;
    }
    if (channel >= 2) {
        return RP_HP_ECI;
    }
    *out = mode == RP_HP_ADC_GAIN_NORMAL ? 1.0f : 20.0f;
    return RP_HP_OK;
}

FAKE_GETTER(rp_HPIsFastDAC_Present, bool, true)
FAKE_GETTER(rp_HPGetFastDACChannelsCount, uint8_t, 2)
FAKE_GETTER(rp_HPGetBaseFastDACSpeedHz, uint32_t, 125000000)
FAKE_GETTER(rp_HPGetFastDACBits, uint8_t, 14)
FAKE_GETTER(rp_HPGetFastDACIsSigned, bool, true)
FAKE_GETTER(rp_HPGetHWDACFullScale, float, 1.0f)
FAKE_CHANNEL_GETTER(rp_HPGetFastDACOutFullScale, float, 2, 1.0f)
FAKE_GETTER(rp_HPGetFastDACMaxLowPassFilterHz, uint32_t, 60000000)
FAKE_GETTER(rp_HPGetGenMinSpeedHz, uint32_t, 0)
FAKE_GETTER(rp_HPGetGenMaxSpeedHz, uint32_t, 50000000)
FAKE_GETTER(rp_HPGetIsGainDACx5, bool, false)
FAKE_GETTER(rp_HPGetIsDAC50OhmMode, bool, false)
FAKE_GETTER(rp_HPGetFastDACIsTempProtection, bool, false)

// 1.1f checks that profile floats come out in their short decimal form
FAKE_GETTER(rp_HPGetSlowADCChannelsCount, uint8_t, 4)
FAKE_CHANNEL_GETTER(rp_HPGetSlowADCIsSigned, bool, 4, false)
FAKE_CHANNEL_GETTER(rp_HPGetSlowADCBits, uint8_t, 4, 12)
FAKE_CHANNEL_GETTER(rp_HPGetSlowADCFullScale, float, 4, 3.5f)
FAKE_GETTER(rp_HPGetSlowDACChannelsCount, uint8_t, 4)
FAKE_CHANNEL_GETTER(rp_HPGetSlowDACIsSigned, bool, 4, false)
FAKE_CHANNEL_GETTER(rp_HPGetSlowDACBits, uint8_t, 4, 8)
FAKE_CHANNEL_GETTER(rp_HPGetSlowDACFullScale, float, 4, 1.1f)

FAKE_GETTER(rp_HPGetIsExternalTriggerLevelPresent, bool, false)
FAKE_GETTER(rp_HPGetIsExternalTriggerFullScale, float, 0.0f)
FAKE_GETTER(rp_HPGetIsExternalTriggerIsSigned, bool, false)
FAKE_GETTER(rp_HPGetGPIO_N_Count, uint8_t, 8)
FAKE_GETTER(rp_HPGetGPIO_P_Count, uint8_t, 8)
FAKE_GETTER(rp_HPGetIsE3Present, bool, false)
FAKE_GETTER(rp_HPGetIsE3HighSpeedGPIO, bool, false)
FAKE_GETTER(rp_HPGetIsE3HighSpeedGPIORate, uint32_t, 0)
FAKE_GETTER(rp_HPGetIsE3QSPIeMMC, bool, false)
FAKE_GETTER(rp_HPGetIsDaisyChainClockAvailable, bool, true)
FAKE_GETTER(rp_HPGetIsPLLControlEnable, bool, false)
FAKE_GETTER(rp_HPGetIsAttenuatorControllerPresent, bool, false)
FAKE_GETTER(rp_HPGetIsDMAinv0_94, bool, true)
FAKE_GETTER(rp_HPGetIsXStreamingAvailable, bool, true)
FAKE_GETTER(rp_HPGetIsCalibrationLogicPresent, bool, false)

int rp_HPGetUserDefinedDefault(const char* key, uint32_t* value) {
    const auto& defaults = fake::state().defaults;
    const auto it = defaults.find(key);
    if (it == defaults.end() || fails("rp_HPGetUserDefinedDefault")) {
        return RP_HP_EU;
    }
    *value = it->second;
    return RP_HP_OK;
}

int rp_HPGetUserDefinedValue(const char* key, uint32_t* value) {
    const auto& user = fake::state().user;
    const auto it = user.find(key);
    if (it == user.end()) {
        return RP_HP_EU;  // as the library: not set
    }
    *value = it->second;
    return RP_HP_OK;
}

int rp_HPWriteUserDefinedValue(const char* key, int value) {
    if (fake::state().writeError != 0) {
        return fake::state().writeError;
    }
    fake::state().user[key] = static_cast<uint32_t>(value);
    return RP_HP_OK;
}

// The printers of the library: a marker line each, to see that the tool calls them.
int rp_HPPrint() {
    std::printf("PROFILE OF THE BOARD\n");
    return fails("rp_HPPrint") ? RP_HP_EU : RP_HP_OK;
}

int rp_HPPrintAll() {
    std::printf("ALL PROFILES\n");
    return RP_HP_OK;
}

int rp_HPPrintPivotTable(char* keys) {
    std::printf("TABLE %s\n", keys);
    return RP_HP_OK;
}

int rp_HPDeleteUserDefinedValue(const char* key) {
    if (fake::state().writeError != 0) {
        return fake::state().writeError;
    }
    fake::state().user.erase(key);
    return RP_HP_OK;
}
