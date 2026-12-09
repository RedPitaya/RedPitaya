/**
 * $Id: $
 *
 * @brief Red Pitaya library API interface implementation
 *
 * @Author Red Pitaya
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <cinttypes>
#include <mutex>
#include <shared_mutex>

#include "acq_handler.h"
#include "analog_mixed_signals.h"
#include "common.h"
#include "common/version.h"
#include "convert.hpp"
#include "daisy.h"
#include "gen_handler.h"
#include "generate.h"
#include "housekeeping.h"
#include "oscilloscope.h"
#include "rp_hw_calib.h"

#include "rp-i2c-max7311-c.h"
#include "rp-i2c-mcp47x6-c.h"

static char version[50];
int g_api_state = 0;
float g_ext_trig_trash = 0;
bool g_split_trig_function_pass = false;

int rp_ReleaseUnsafe();

std::shared_mutex g_initMutex;
std::mutex g_acqMutex;
std::mutex g_acqMutexCh[RP_CH_4 + 1];
std::mutex g_genMutex;
std::mutex g_hpMutex;
std::mutex g_adioMutex;

/**
 * Global methods
 */

int rp_InitAddresses() {
    std::unique_lock lock(g_initMutex);
    if (g_api_state)
        return RP_EOOR;
    int ret = cmn_Init();
    if (ret != RP_OK) {
        ERROR_LOG("Error open /dev/uio/api@40000000. Code:  %d", ret)
        rp_ReleaseUnsafe();
        return ret;
    }

    ret = hk_Init();
    if (ret != RP_HP_OK) {
        ERROR_LOG("Error init HK. Code: %d", ret)
        rp_ReleaseUnsafe();
        return ret;
    }

    ret = ams_Init();
    if (ret != RP_OK) {
        ERROR_LOG("Error init ams regset. Code:  %d", ret)
        rp_ReleaseUnsafe();
        return ret;
    }

    ret = daisy_Init();
    if (ret != RP_OK) {
        ERROR_LOG("Error init daisy regset. Code:  %d", ret)
        rp_ReleaseUnsafe();
        return ret;
    }

    if (rp_HPIsFastDAC_PresentOrDefault()) {
        ret = generate_Init();
        if (ret != RP_OK) {
            ERROR_LOG("Error init generator regset. Code:  %d", ret)
            rp_ReleaseUnsafe();
            return ret;
        }
    }

    ret = osc_Init(rp_HPGetFastADCChannelsCountOrDefault());
    if (ret != RP_OK) {
        ERROR_LOG("Error init osc regset. Code:  %d", ret)
        rp_ReleaseUnsafe();
        return ret;
    }
    g_api_state = true;
    return RP_OK;
}

int rp_Init() {
    if (!rp_IsApiInit()) {
        ECHECK(rp_InitAddresses())
    }
    int ret = rp_CalibInit();
    if (ret != RP_HP_OK) {
        rp_Release();
        return ret;
    }

    ret = rp_Reset();
    if (ret != RP_OK) {
        ERROR_LOG("Error reset regset. Code:  %d", ret)
        rp_Release();
        return ret;
    }

    return ret;
}

int rp_InitReset(bool reset) {
    if (!rp_IsApiInit()) {
        ECHECK(rp_InitAddresses())
    }
    if (reset) {
        int ret = rp_Reset();
        if (ret != RP_OK) {
            ERROR_LOG("Error reset regset. Code:  %d", ret)
            rp_Release();
            return ret;
        }
    }
    return RP_OK;
}

int rp_IsApiInit() {
    return g_api_state;
}

int rp_ReleaseUnsafe() {
    ECHECK_NO_RET(osc_Release())
    ECHECK_NO_RET(generate_Release())
    ECHECK_NO_RET(ams_Release())
    ECHECK_NO_RET(hk_Release())
    ECHECK_NO_RET(daisy_Release())
    ECHECK_NO_RET(cmn_Release())
    g_api_state = false;
    return RP_OK;
}

int rp_Release() {
    std::unique_lock lock(g_initMutex);
    return rp_ReleaseUnsafe();
}

int rp_Reset() {
    rp_DpinReset();  // No need check ret value
    ECHECK(hk_Reset())
    ECHECK(rp_AOpinReset())

    if (rp_HPIsFastDAC_PresentOrDefault()) {
        ECHECK(rp_GenReset())
    }

    ECHECK(rp_AcqReset())
    return RP_OK;
}

const char* rp_GetVersion() {
    sprintf(version, "%s (%s)", VERSION_STR, REVISION_STR);
    return version;
}

const char* rp_GetError(int errorCode) {
    switch (errorCode) {
        case RP_OK:
            return "OK";
        case RP_EOED:
            return "Failed to Open EEPROM Device.";
        case RP_EOMD:
            return "Failed to open memory device.";
        case RP_ECMD:
            return "Failed to close memory device.";
        case RP_EMMD:
            return "Failed to map memory device.";
        case RP_EUMD:
            return "Failed to unmap memory device.";
        case RP_EOOR:
            return "Value out of range.";
        case RP_ELID:
            return "LED input direction is not valid.";
        case RP_EMRO:
            return "Modifying read only filed is not allowed.";
        case RP_EWIP:
            return "Writing to input pin is not valid.";
        case RP_EPN:
            return "Invalid Pin number.";
        case RP_UIA:
            return "Uninitialized Input Argument.";
        case RP_FCA:
            return "Failed to Find Calibration Parameters.";
        case RP_RCA:
            return "Failed to Read Calibration Parameters.";
        case RP_BTS:
            return "Buffer too small";
        case RP_EIPV:
            return "Invalid parameter value";
        case RP_EUF:
            return "Unsupported Feature";
        case RP_ENN:
            return "Data not normalized";
        case RP_EFOB:
            return "Failed to open bus";
        case RP_EFCB:
            return "Failed to close bus";
        case RP_EABA:
            return "Failed to acquire bus access";
        case RP_EFRB:
            return "Failed to read from the bus";
        case RP_EFWB:
            return "Failed to write to the bus";
        case RP_EMNC:
            return "Extension module not connected";
        case RP_NOTS:
            return "Command not supported";
        case RP_EAM:
            return "Error allocate memory";
        case RP_EANI:
            return "Api not initialized";
        case RP_EOP:
            return "Execution error";
        case RP_ETIM:
            return "Interrupt wait timeout";
        case RP_EIS:
            return "Interrupt does not match interrupt status";
        case RP_EID:
            return "Interruptions are disabled in the settings";
        default:
            return "Unknown error";
    }
}

int rp_PrintHouseRegset() {
    std::shared_lock lock(g_initMutex);
    return hk_printRegset();
}

int rp_PrintOscRegset() {
    std::shared_lock lock(g_initMutex);
    return osc_printRegset();
}

int rp_PrintAsgRegset() {
    std::shared_lock lock(g_initMutex);
    return generate_printRegset();
}

int rp_PrintAsgChannelData(rp_channel_t channel) {
    std::shared_lock lock(g_initMutex);
    return generate_printChannelData(channel);
}

int rp_PrintAmsRegset() {
    std::shared_lock lock(g_initMutex);
    return ams_printRegset();
}

int rp_PrintDaisyRegset() {
    std::shared_lock lock(g_initMutex);
    return daisy_printRegset();
}

/**
 * Identification
 */

int rp_IdGetID(uint32_t* id) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *id = ioread32(&hk_loc->id);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *id = ioread32(&hk_loc->id);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *id = ioread32(&hk_loc->id);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *id = ioread32(&hk_loc->id);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_IdGetDNA(uint64_t* dna) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *dna = ((uint64_t)ioread32(&hk_loc->dna_hi) << 32) | ((uint64_t)ioread32(&hk_loc->dna_lo) << 0);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *dna = ((uint64_t)ioread32(&hk_loc->dna_hi) << 32) | ((uint64_t)ioread32(&hk_loc->dna_lo) << 0);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *dna = ((uint64_t)ioread32(&hk_loc->dna_hi) << 32) | ((uint64_t)ioread32(&hk_loc->dna_lo) << 0);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *dna = ((uint64_t)ioread32(&hk_loc->dna_hi) << 32) | ((uint64_t)ioread32(&hk_loc->dna_lo) << 0);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GetFreqCounter(uint32_t* value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *value = hk_loc->acq_clock_counter;
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *value = hk_loc->acq_clock_counter;
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *value = hk_loc->acq_clock_counter;
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *value = hk_loc->acq_clock_counter;
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

/**
 * LED methods
 */

int rp_LEDSetState(uint32_t state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->led_control);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->led_control);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->led_control);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->led_control);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_LEDGetState(uint32_t* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->led_control);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->led_control);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->led_control);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->led_control);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

/**
 * GPIO methods
 */

int rp_GPIOnSetDirection(uint32_t direction) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_n);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_n);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_n);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_n);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GPIOnGetDirection(uint32_t* direction) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_n);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_n);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_n);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_n);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GPIOnSetState(uint32_t state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_n);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_n);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_n);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_n);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GPIOnGetState(uint32_t* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_n);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_n);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_n);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_n);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GPIOpSetDirection(uint32_t direction) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_p);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_p);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_p);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(direction, &hk_loc->ex_cd_p);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GPIOpGetDirection(uint32_t* direction) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_p);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_p);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_p);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *direction = ioread32(&hk_loc->ex_cd_p);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GPIOpSetState(uint32_t state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_p);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_p);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_p);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(state, &hk_loc->ex_co_p);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GPIOpGetState(uint32_t* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_p);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_p);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_p);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            *state = ioread32(&hk_loc->ex_ci_p);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

/**
 * Digital Pin Input Output methods
 */

int rp_DpinReset() {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(0, &hk_loc->ex_cd_p);
            iowrite32(0, &hk_loc->ex_cd_n);
            iowrite32(0, &hk_loc->ex_co_p);
            iowrite32(0, &hk_loc->ex_co_n);
            iowrite32(0, &hk_loc->led_control);
            iowrite32(0, &hk_loc->digital_loop);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(0, &hk_loc->ex_cd_p);
            iowrite32(0, &hk_loc->ex_cd_n);
            iowrite32(0, &hk_loc->ex_co_p);
            iowrite32(0, &hk_loc->ex_co_n);
            iowrite32(0, &hk_loc->led_control);
            iowrite32(0, &hk_loc->digital_loop);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(0, &hk_loc->ex_cd_p);
            iowrite32(0, &hk_loc->ex_cd_n);
            iowrite32(0, &hk_loc->ex_co_p);
            iowrite32(0, &hk_loc->ex_co_n);
            iowrite32(0, &hk_loc->led_control);
            iowrite32(0, &hk_loc->digital_loop);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32(0, &hk_loc->ex_cd_p);
            iowrite32(0, &hk_loc->ex_cd_n);
            iowrite32(0, &hk_loc->ex_co_p);
            iowrite32(0, &hk_loc->ex_co_n);
            iowrite32(0, &hk_loc->led_control);
            iowrite32(0, &hk_loc->digital_loop);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_DpinSetDirection(rp_dpin_t _pin, rp_pinDirection_t direction) {
    int pin = _pin;
    uint8_t gpio_N, gpio_P;
    int retval = rp_HPGetGPIO_N_Count(&gpio_N);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO N count %d", retval)
        return retval;
    }
    retval = rp_HPGetGPIO_P_Count(&gpio_P);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO P count %d", retval)
        return retval;
    }

    uint32_t tmp;
    if (pin < RP_DIO0_P) {
        // LEDS
        return (direction == RP_OUT ? RP_OK : RP_ELID);
    } else if (pin < RP_DIO0_N) {
        // DIO_P
        pin -= (int)RP_DIO0_P;
        if (pin >= gpio_P) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOpGetDirection(&tmp))
        ECHECK(rp_GPIOpSetDirection((tmp & ~(1 << pin)) | ((direction << pin) & (1 << pin))))
    } else {
        // DIO_N
        pin -= (int)RP_DIO0_N;
        if (pin >= gpio_N) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOnGetDirection(&tmp))
        ECHECK(rp_GPIOnSetDirection((tmp & ~(1 << pin)) | ((direction << pin) & (1 << pin))))
    }
    return RP_OK;
}

int rp_DpinGetDirection(rp_dpin_t _pin, rp_pinDirection_t* direction) {
    int pin = _pin;
    uint8_t gpio_N, gpio_P;
    int retval = rp_HPGetGPIO_N_Count(&gpio_N);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO N count %d", retval)
        return retval;
    }
    retval = rp_HPGetGPIO_P_Count(&gpio_P);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO P count %d", retval)
        return retval;
    }

    uint32_t tmp;
    if (pin < RP_DIO0_P) {
        // LEDS
        *direction = RP_OUT;
    } else if (pin < RP_DIO0_N) {
        // DIO_P
        pin -= (int)RP_DIO0_P;
        if (pin >= gpio_P) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOpGetDirection(&tmp))
        *direction = (rp_pinDirection_t)((tmp >> pin) & 0x1);
    } else {
        // DIO_N
        pin -= (int)RP_DIO0_N;
        if (pin >= gpio_N) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOnGetDirection(&tmp))
        *direction = (rp_pinDirection_t)((tmp >> pin) & 0x1);
    }
    return RP_OK;
}

int rp_DpinSetState(rp_dpin_t _pin, rp_pinState_t state) {
    int pin = _pin;
    uint8_t gpio_N, gpio_P;
    int retval = rp_HPGetGPIO_N_Count(&gpio_N);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO N count %d", retval)
        return retval;
    }
    retval = rp_HPGetGPIO_P_Count(&gpio_P);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO P count %d", retval)
        return retval;
    }

    uint32_t tmp;

    if (pin < RP_DIO0_P) {
        // LEDS
        ECHECK(rp_LEDGetState(&tmp))
        ECHECK(rp_LEDSetState((tmp & ~(1 << pin)) | ((state << pin) & (1 << pin))))
    } else if (pin < RP_DIO0_N) {
        // DIO_P
        pin -= (int)RP_DIO0_P;
        if (pin >= gpio_P) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOpGetState(&tmp))
        ECHECK(rp_GPIOpSetState((tmp & ~(1 << pin)) | ((state << pin) & (1 << pin))))
    } else {
        // DIO_N
        pin -= (int)RP_DIO0_N;
        if (pin >= gpio_N) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOnGetState(&tmp))
        ECHECK(rp_GPIOnSetState((tmp & ~(1 << pin)) | ((state << pin) & (1 << pin))))
    }
    return RP_OK;
}

int rp_DpinGetState(rp_dpin_t _pin, rp_pinState_t* state) {
    int pin = _pin;
    uint8_t gpio_N, gpio_P;
    int retval = rp_HPGetGPIO_N_Count(&gpio_N);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO N count %d", retval)
        return retval;
    }
    retval = rp_HPGetGPIO_P_Count(&gpio_P);
    if (retval != RP_HP_OK) {
        ERROR_LOG("Get GPIO P count %d", retval)
        return retval;
    }

    uint32_t tmp;
    if (pin < RP_DIO0_P) {
        // LEDS
        ECHECK(rp_LEDGetState(&tmp))
        *state = (rp_pinState_t)((tmp >> pin) & 0x1);
    } else if (pin < RP_DIO0_N) {
        // DIO_P
        pin -= (int)RP_DIO0_P;
        if (pin >= gpio_P) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOpGetState(&tmp))
        *state = (rp_pinState_t)((tmp >> pin) & 0x1);
    } else {
        // DIO_N
        pin -= (int)RP_DIO0_N;
        if (pin >= gpio_N) {
            return RP_EUF;
        }
        ECHECK(rp_GPIOnGetState(&tmp))
        *state = (rp_pinState_t)((tmp >> pin) & 0x1);
    }
    return RP_OK;
}

/**
 * Digital loop
 */

int rp_EnableDigitalLoop(bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    hk_version_t ver = house_getHKVersion();
    switch (ver) {
        case HK_V1: {
            housekeeping_control_v1_t* hk_loc = (housekeeping_control_v1_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32((uint32_t)enable, &hk_loc->digital_loop);
            return RP_OK;
        }
        case HK_V2: {
            housekeeping_control_v2_t* hk_loc = (housekeeping_control_v2_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32((uint32_t)enable, &hk_loc->digital_loop);
            return RP_OK;
        }
        case HK_V3: {
            housekeeping_control_v3_t* hk_loc = (housekeeping_control_v3_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32((uint32_t)enable, &hk_loc->digital_loop);
            return RP_OK;
        }
        case HK_V4: {
            housekeeping_control_v4_t* hk_loc = (housekeeping_control_v4_t*)hk_GetHK();
            if (hk_loc == NULL)
                return RP_EANI;
            iowrite32((uint32_t)enable, &hk_loc->digital_loop);
            return RP_OK;
        }
        default:
            return RP_NOTS;
    }
    return RP_NOTS;
}

int rp_GetPllControlEnable(bool* enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_GetPllControlEnable(enable);
}

int rp_SetPllControlEnable(bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_SetPllControlEnable(enable);
}

int rp_GetPllControlLocked(bool* status) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_GetPllControlLocked(status);
}

int rp_SetEnableDaisyChainTrigSync(bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_SetEnableDaisyChainSync(enable);
}

int rp_GetEnableDaisyChainTrigSync(bool* status) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_GetEnableDaisyChainSync(status);
}

int rp_SetEnableDaisyChainClockSync(bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    if (!rp_HPGetIsDaisyChainClockAvailableOrDefault())
        return RP_NOTS;

    int ret = daisy_SetTXEnable(enable);
    if (ret != RP_OK) {
        return ret;
    }

    ret = daisy_SetRXEnable(enable);

    if (ret != RP_OK) {
        return ret;
    }

    return ret;
}

int rp_GetEnableDaisyChainClockSync(bool* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    if (!rp_HPGetIsDaisyChainClockAvailableOrDefault())
        return RP_NOTS;

    bool stx, srx;

    int ret = daisy_GetTXEnable(&stx);
    if (ret != RP_OK) {
        return ret;
    }

    ret = daisy_GetRXEnable(&srx);

    if (ret != RP_OK) {
        return ret;
    }

    *state = stx & srx;

    return ret;
}

int rp_GetDaisyChainTrigReg(uint32_t* value) {
    if (value == NULL)
        return RP_EIPV;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_GetExtTriggerReg(value);
}

int rp_GetDaisyChainClockSyncTxRx(bool* tx, bool* rx) {
    if (tx == NULL || rx == NULL)
        return RP_EIPV;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    if (!rp_HPGetIsDaisyChainClockAvailableOrDefault())
        return RP_NOTS;
    int ret = daisy_GetTXEnable(tx);
    if (ret != RP_OK) {
        return ret;
    }
    return daisy_GetRXEnable(rx);
}

int rp_SetDpinEnableTrigOutput(bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_SetDpinEnableTrigOutput(enable);
}

int rp_GetDpinEnableTrigOutput(bool* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_GetDpinEnableTrigOutput(state);
}

int rp_SetSourceTrigOutput(rp_outTiggerMode_t mode) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_SetSourceTrigOutput(mode);
}

int rp_GetSourceTrigOutput(rp_outTiggerMode_t* mode) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_GetSourceTrigOutput(mode);
}

int rp_SetCANModeEnable(bool _enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_SetCANModeEnable(_enable);
}

int rp_GetCANModeEnable(bool* _enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_hpMutex);
    return house_GetCANModeEnable(_enable);
}

/** @name Analog Inputs/Outputs
 */
///@{

int rp_ApinReset() {
    return rp_AOpinReset();
}

int rp_ApinGetValue(rp_apin_t pin, float* value, uint32_t* raw) {
    if (pin <= RP_AOUT3) {
        return rp_AOpinGetValue(pin - RP_AOUT0, value, raw);
    } else if (pin <= RP_AIN3) {
        return rp_AIpinGetValue(pin - RP_AIN0, value, raw);
    }
    return RP_EPN;
}

int rp_ApinGetValueRaw(rp_apin_t pin, uint32_t* value) {
    if (pin <= RP_AOUT3) {
        return rp_AOpinGetValueRaw(pin - RP_AOUT0, value);
    } else if (pin <= RP_AIN3) {
        return rp_AIpinGetValueRaw(pin - RP_AIN0, value);
    }
    return RP_EPN;
}

int rp_ApinSetValue(rp_apin_t pin, float value) {
    if (pin <= RP_AOUT3) {
        return rp_AOpinSetValue(pin - RP_AOUT0, value);
    }
    return RP_EPN;
}

int rp_ApinSetValueRaw(rp_apin_t pin, uint32_t value) {
    if (pin <= RP_AOUT3) {
        return rp_AOpinSetValueRaw(pin - RP_AOUT0, value);
    }
    return RP_EPN;
}

int rp_ApinGetRange(rp_apin_t pin, float* min_val, float* max_val) {
    rp_channel_calib_t ch = convertPINCh(pin);
    if (pin >= RP_AOUT0 && pin <= RP_AOUT3) {
        float fs = rp_HPGetSlowDACFullScaleOrDefault(ch);
        *min_val = rp_HPGetSlowDACIsSignedOrDefault(ch) ? -fs : 0;
        *max_val = fs;
        return RP_OK;
    }

    if (pin >= RP_AIN0 && pin <= RP_AIN3) {
        float fs = rp_HPGetSlowADCFullScaleOrDefault(ch);
        *min_val = rp_HPGetSlowADCIsSignedOrDefault(ch) ? -fs : 0;
        *max_val = fs;
        return RP_OK;
    }
    return RP_EPN;
}

/**
 * Analog Inputs
 */

int rp_AIpinGetValueRaw(unsigned int pin, uint32_t* value) {
    if (value == NULL)
        return RP_EPN;

    const char* path;
    switch (pin) {
        case 0:
            path = "/sys/devices/soc0/axi/83c00000.xadc_wiz/iio:device1/in_voltage9_raw";
            break;
        case 1:
            path = "/sys/devices/soc0/axi/83c00000.xadc_wiz/iio:device1/in_voltage11_raw";
            break;
        case 2:
            path = "/sys/devices/soc0/axi/83c00000.xadc_wiz/iio:device1/in_voltage10_raw";
            break;
        case 3:
            path = "/sys/devices/soc0/axi/83c00000.xadc_wiz/iio:device1/in_voltage8_raw";
            break;
        case 4:
            path = "/sys/devices/soc0/axi/83c00000.xadc_wiz/iio:device1/in_voltage12_raw";
            break;
        default:
            return RP_EPN;
    }

    FILE* fp = fopen(path, "r");
    if (fp == NULL)
        return RP_EPN;

    int ret = 0;

    if (fscanf(fp, "%" SCNu32, value) != 1)
        ret = RP_EPN;

    fclose(fp);
    return ret;
}

int rp_AIpinGetValue(int unsigned pin, float* value, uint32_t* raw) {
    uint32_t value_raw;
    int result = rp_AIpinGetValueRaw(pin, &value_raw);
    rp_channel_calib_t ch = convertPINCh((rp_apin_t)pin);

    float fs = 0;
    if (rp_HPGetSlowADCFullScale(ch, &fs) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC full scale");
        return RP_EOOR;
    }

    bool is_signed = false;
    if (rp_HPGetSlowADCIsSigned(ch, &is_signed) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC sign state");
        return RP_EOOR;
    }

    uint8_t bits = 0;
    if (rp_HPGetSlowADCBits(ch, &bits) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC bits");
        return RP_EOOR;
    }
    if (is_signed) {
        *value = cmn_convertToVoltSigned(value_raw, bits, fs, 1000, 1000, 0);
    } else {
        *value = cmn_convertToVoltUnsigned(value_raw, bits, fs, 1000, 1000, 0);
    }
    *raw = value_raw;
    return result;
}

/**
 * Analog Outputs
 */

int rp_AOpinReset() {
    for (int unsigned pin = 0; pin < 4; pin++) {
        ECHECK(rp_AOpinSetValueRaw(pin, 0))
    }
    return RP_OK;
}

int rp_AOpinSetValueRaw(int unsigned pin, uint32_t value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_adioMutex);

    if (pin >= 4) {
        return RP_EPN;
    }

    rp_channel_calib_t ch = convertPINCh((rp_apin_t)pin);

    uint8_t bits = 0;
    if (rp_HPGetSlowADCBits(ch, &bits) != RP_HP_OK) {
        ERROR_LOG("Can't get slow DAC bits");
        return RP_EOOR;
    }
    uint32_t max_value = (1 << bits);
    uint32_t mask = max_value - 1;
    if (value >= max_value) {
        return RP_EOOR;
    }
    if (ams == NULL)
        return RP_EANI;
    iowrite32((value & mask) << 16, &ams->dac[pin]);
    return RP_OK;
}

int rp_AOpinSetValue(int unsigned pin, float value) {
    rp_channel_calib_t ch = convertPINCh((rp_apin_t)pin);

    float fs = 0;
    if (rp_HPGetSlowDACFullScale(ch, &fs) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC full scale");
        return RP_EOOR;
    }

    bool is_signed = false;
    if (rp_HPGetSlowDACIsSigned(ch, &is_signed) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC sign state");
        return RP_EOOR;
    }

    uint8_t bits = 0;
    if (rp_HPGetSlowDACBits(ch, &bits) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC bits");
        return RP_EOOR;
    }

    uint32_t value_raw = cmn_convertToCnt(value, bits, fs, is_signed, 1, 0);
    return rp_AOpinSetValueRaw(pin, value_raw);
}

int rp_AOpinGetValueRaw(int unsigned pin, uint32_t* value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockHP(g_adioMutex);
    if (pin >= 4) {
        return RP_EPN;
    }

    rp_channel_calib_t ch = convertPINCh((rp_apin_t)pin);

    uint8_t bits = 0;
    if (rp_HPGetSlowADCBits(ch, &bits) != RP_HP_OK) {
        ERROR_LOG("Can't get slow DAC bits");
        return RP_EOOR;
    }
    uint32_t max_value = (1 << bits);
    uint32_t mask = max_value - 1;
    if (ams == NULL)
        return RP_EANI;
    *value = (ioread32(&ams->dac[pin]) >> 16) & mask;
    return RP_OK;
}

int rp_AOpinGetValue(int unsigned pin, float* value, uint32_t* raw) {

    uint32_t value_raw;
    int result = rp_AOpinGetValueRaw(pin, &value_raw);
    ECHECK(result)
    rp_channel_calib_t ch = convertPINCh((rp_apin_t)pin);

    float fs = 0;
    if (rp_HPGetSlowDACFullScale(ch, &fs) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC full scale");
        return RP_EOOR;
    }

    bool is_signed = false;
    if (rp_HPGetSlowDACIsSigned(ch, &is_signed) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC sign state");
        return RP_EOOR;
    }

    uint8_t bits = 0;
    if (rp_HPGetSlowDACBits(ch, &bits) != RP_HP_OK) {
        ERROR_LOG("Can't get slow ADC bits");
        return RP_EOOR;
    }
    if (is_signed) {
        *value = cmn_convertToVoltSigned(value_raw, bits, fs, 1000, 1000, 0);
    } else {
        *value = cmn_convertToVoltUnsigned(value_raw, bits, fs, 1000, 1000, 0);
    }
    *raw = value_raw;
    return result;
}

int rp_AOpinGetRange(int unsigned pin, float* min_val, float* max_val) {
    rp_channel_calib_t ch = convertPINCh((rp_apin_t)pin);
    if (pin <= RP_AOUT3) {
        float fs = rp_HPGetSlowDACFullScaleOrDefault(ch);
        *min_val = rp_HPGetSlowDACIsSignedOrDefault(ch) ? -fs : 0;
        *max_val = fs;
        return RP_OK;
    }
    return RP_EPN;
}

/**
 * Acquire methods
 */

int rp_AcqSetArmKeep(bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetArmKeep(RP_CH_1, enable);
}

int rp_AcqGetArmKeep(bool* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetArmKeep(RP_CH_1, state);
}

int rp_AcqSet16BitMode(bool enable) {
    if (!rp_HPGetIsFastADC16BitModeOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_Set16BitMode(enable);
}

int rp_AcqGet16BitMode(bool* state) {
    if (!rp_HPGetIsFastADC16BitModeOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_Get16BitMode(state);
}

int rp_AcqSetArmKeepCh(rp_channel_t channel, bool enable) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetArmKeep(channel, enable);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetArmKeep(enable);
    }
    return RP_NOTS;
}

int rp_AcqGetArmKeepCh(rp_channel_t channel, bool* state) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetArmKeep(channel, state);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetArmKeep(state);
    }
    return RP_NOTS;
}

int rp_AcqGetBufferFillState(bool* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetBufferFillState(RP_CH_1, state);
}

int rp_AcqGetBufferFillStateCh(rp_channel_t channel, bool* state) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetBufferFillState(channel, state);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetBufferFillState(state);
    }
    return RP_NOTS;
}

int rp_AcqAxiGetBufferFillState(rp_channel_t channel, bool* state) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetBufferFillState(channel, state);
}

int rp_AcqSetDecimation(rp_acq_decimation_t decimation) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetDecimation(RP_CH_1, decimation);
}

int rp_AcqGetDecimation(rp_acq_decimation_t* decimation) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetDecimation(RP_CH_1, decimation);
}

int rp_AcqSetDecimationCh(rp_channel_t channel, rp_acq_decimation_t decimation) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetDecimation(channel, decimation);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetDecimation(decimation);
    }
    return RP_NOTS;
}

int rp_AcqGetDecimationCh(rp_channel_t channel, rp_acq_decimation_t* decimation) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetDecimation(channel, decimation);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetDecimation(decimation);
    }
    return RP_NOTS;
}

int rp_AcqSetDecimationFactor(uint32_t decimation) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetDecimationFactor(RP_CH_1, decimation);
}

int rp_AcqGetDecimationFactor(uint32_t* decimation) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetDecimationFactor(RP_CH_1, decimation);
}

int rp_AcqSetDecimationFactorCh(rp_channel_t channel, uint32_t decimation) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetDecimationFactor(channel, decimation);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetDecimationFactor(decimation);
    }
    return RP_NOTS;
}

int rp_AcqGetDecimationFactorCh(rp_channel_t channel, uint32_t* decimation) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetDecimationFactor(channel, decimation);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetDecimationFactor(decimation);
    }
    return RP_NOTS;
}

int rp_AcqAxiSetDecimationFactor(uint32_t decimation) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_axi_SetDecimationFactor(RP_CH_1, decimation);
}

int rp_AcqAxiSetDecimationFactorCh(rp_channel_t channel, uint32_t decimation) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_axi_SetDecimationFactor(channel, decimation);
    } else if (g_split_trig_function_pass) {
        return rp_AcqAxiSetDecimationFactor(decimation);
    }
    return RP_NOTS;
}

int rp_AcqAxiGetDecimationFactor(uint32_t* decimation) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_axi_GetDecimationFactor(RP_CH_1, decimation);
}

int rp_AcqAxiGetDecimationFactorCh(rp_channel_t channel, uint32_t* decimation) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_axi_GetDecimationFactor(channel, decimation);
    } else if (g_split_trig_function_pass) {
        return rp_AcqAxiGetDecimationFactor(decimation);
    }
    return RP_NOTS;
}

int rp_AcqConvertFactorToDecimation(uint32_t factor, rp_acq_decimation_t* decimation) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_ConvertFactorToDecimation(factor, decimation);
}

int rp_AcqGetSamplingRateHz(float* sampling_rate) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetSamplingRateHz(RP_CH_1, sampling_rate);
}

int rp_AcqGetSamplingRateHzCh(rp_channel_t channel, float* sampling_rate) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetSamplingRateHz(channel, sampling_rate);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetSamplingRateHz(sampling_rate);
    }
    return RP_NOTS;
}

int rp_AcqSetAveraging(bool enabled) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetAveraging(RP_CH_1, enabled);
}

int rp_AcqGetAveraging(bool* enabled) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetAveraging(RP_CH_1, enabled);
}

int rp_AcqSetAveragingCh(rp_channel_t channel, bool enabled) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetAveraging(channel, enabled);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetAveraging(enabled);
    }
    return RP_NOTS;
}

int rp_AcqGetAveragingCh(rp_channel_t channel, bool* enabled) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetAveraging(channel, enabled);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetAveraging(enabled);
    }
    return RP_NOTS;
}

int rp_AcqSetTriggerSrc(rp_acq_trig_src_t source) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetTriggerSrc(RP_CH_1, source);
}

int rp_AcqGetTriggerSrc(rp_acq_trig_src_t* source) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerSrc(RP_CH_1, source);
}

int rp_AcqSetTriggerSrcCh(rp_channel_t channel, rp_acq_trig_src_t source) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetTriggerSrc(channel, source);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetTriggerSrc(source);
    }
    return RP_NOTS;
}

int rp_AcqGetTriggerSrcCh(rp_channel_t channel, rp_acq_trig_src_t* source) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetTriggerSrc(channel, source);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetTriggerSrc(source);
    }
    return RP_NOTS;
}

int rp_AcqGetTriggerState(rp_acq_trig_state_t* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerState(RP_CH_1, state);
}

int rp_AcqGetTriggerStateCh(rp_channel_t channel, rp_acq_trig_state_t* state) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetTriggerState(channel, state);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetTriggerState(state);
    }
    return RP_NOTS;
}

int rp_AcqSetTriggerDelay(int32_t decimated_data_num) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetTriggerDelay(RP_CH_1, decimated_data_num);
}

int rp_AcqSetTriggerDelayCh(rp_channel_t channel, int32_t decimated_data_num) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetTriggerDelay(channel, decimated_data_num);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetTriggerDelay(decimated_data_num);
    }
    return RP_NOTS;
}

int rp_AcqSetTriggerDelayDirect(uint32_t decimated_data_num) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetTriggerDelayDirect(RP_CH_1, decimated_data_num);
}

int rp_AcqSetTriggerDelayDirectCh(rp_channel_t channel, uint32_t decimated_data_num) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetTriggerDelayDirect(channel, decimated_data_num);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetTriggerDelayDirect(decimated_data_num);
    }
    return RP_NOTS;
}

int rp_AcqAxiSetTriggerDelay(rp_channel_t channel, int32_t decimated_data_num) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_SetTriggerDelay(channel, decimated_data_num);
}

int rp_AcqAxiGetTriggerDelay(rp_channel_t channel, int32_t* decimated_data_num) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetTriggerDelay(channel, decimated_data_num);
}

int rp_AcqGetTriggerDelay(int32_t* decimated_data_num) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerDelay(RP_CH_1, decimated_data_num);
}

int rp_AcqGetTriggerDelayCh(rp_channel_t channel, int32_t* decimated_data_num) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetTriggerDelay(channel, decimated_data_num);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetTriggerDelay(decimated_data_num);
    }
    return RP_NOTS;
}

int rp_AcqGetTriggerDelayDirect(uint32_t* decimated_data_num) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerDelayDirect(RP_CH_1, decimated_data_num);
}

int rp_AcqGetTriggerDelayDirectCh(rp_channel_t channel, uint32_t* decimated_data_num) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetTriggerDelayDirect(channel, decimated_data_num);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetTriggerDelayDirect(decimated_data_num);
    }
    return RP_NOTS;
}

int rp_AcqSetTriggerDelayNs(int64_t time_ns) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetTriggerDelayNs(RP_CH_1, time_ns);
}

int rp_AcqSetTriggerDelayNsCh(rp_channel_t channel, int64_t time_ns) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetTriggerDelayNs(channel, time_ns);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetTriggerDelayNs(time_ns);
    }
    return RP_NOTS;
}

int rp_AcqGetTriggerDelayNs(int64_t* time_ns) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerDelayNs(RP_CH_1, time_ns);
}

int rp_AcqGetTriggerDelayNsCh(rp_channel_t channel, int64_t* time_ns) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetTriggerDelayNs(channel, time_ns);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetTriggerDelayNs(time_ns);
    }
    return RP_NOTS;
}

int rp_AcqSetTriggerDelayNsDirect(uint64_t time_ns) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetTriggerDelayNsDirect(RP_CH_1, time_ns);
}

int rp_AcqSetTriggerDelayNsDirectCh(rp_channel_t channel, uint64_t time_ns) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetTriggerDelayNsDirect(channel, time_ns);
    } else if (g_split_trig_function_pass) {
        return rp_AcqSetTriggerDelayNsDirect(time_ns);
    }
    return RP_NOTS;
}

int rp_AcqGetTriggerDelayNsDirect(uint64_t* time_ns) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerDelayNsDirect(RP_CH_1, time_ns);
}

int rp_AcqGetTriggerDelayNsDirectCh(rp_channel_t channel, uint64_t* time_ns) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetTriggerDelayNsDirect(channel, time_ns);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetTriggerDelayNsDirect(time_ns);
    }
    return RP_NOTS;
}

int rp_AcqGetPreTriggerCounter(uint32_t* value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetPreTriggerCounter(RP_CH_1, value);
}

int rp_AcqGetPreTriggerCounterCh(rp_channel_t channel, uint32_t* value) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetPreTriggerCounter(channel, value);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetPreTriggerCounter(value);
    }
    return RP_NOTS;
}

int rp_AcqGetGain(rp_channel_t channel, rp_pinState_t* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetGain(channel, state);
}

int rp_AcqGetGainV(rp_channel_t channel, float* voltage) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetGainV(channel, voltage);
}

int rp_AcqSetGain(rp_channel_t channel, rp_pinState_t state) {
    if (rp_HPGetFastADCIsLV_HVOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetGain(channel, state);
    }
    return RP_NOTS;
}

int rp_AcqGetTriggerLevel(rp_channel_trigger_t channel, float* voltage) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerLevel(channel, voltage);
}

int rp_AcqSetTriggerLevel(rp_channel_trigger_t channel, float voltage) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetTriggerLevel(channel, voltage);
}

int rp_AcqGetTriggerHyst(float* voltage) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetTriggerHyst(voltage);
}

int rp_AcqSetTriggerHyst(float voltage) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetTriggerHyst(voltage);
}

int rp_AcqGetWritePointer(uint32_t* pos) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetWritePointer(RP_CH_1, pos);
}

int rp_AcqGetWritePointerCh(rp_channel_t channel, uint32_t* pos) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetWritePointer(channel, pos);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetWritePointer(pos);
    }

    return RP_NOTS;
}

int rp_AcqAxiGetWritePointer(rp_channel_t channel, uint32_t* pos) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetWritePointer(channel, pos);
}

int rp_AcqGetWritePointerAtTrig(uint32_t* pos) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetWritePointerAtTrig(RP_CH_1, pos);
}

int rp_AcqGetWritePointerAtTrigCh(rp_channel_t channel, uint32_t* pos) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        bool state;
        int ret = rp_AcqGetSplitTrigger(&state);
        if (ret != RP_OK) {
            return ret;
        }
        if (state) {
            std::shared_lock lock(g_initMutex);
            std::lock_guard lockACQ(g_acqMutex);
            std::lock_guard lockACQCh(g_acqMutexCh[channel]);
            return acq_GetWritePointerAtTrig(channel, pos);
        } else
            return rp_AcqGetWritePointerAtTrig(pos);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetWritePointerAtTrig(pos);
    }

    return RP_NOTS;
}

int rp_AcqAxiGetWritePointerAtTrig(rp_channel_t channel, uint32_t* pos) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetWritePointerAtTrig(channel, pos);
}

int rp_AcqStart() {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    auto ret = acq_Start(RP_CH_1);
    if (ret == RP_OK) {
        acq_IntUnmask();
    }
    return ret;
}

int rp_AcqStartCh(rp_channel_t channel) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        auto ret = acq_Start(channel);
        if (ret == RP_OK) {
            acq_IntUnmaskCh(channel);
        }
        return ret;
    } else if (g_split_trig_function_pass) {
        return rp_AcqStart();
    }

    return RP_NOTS;
}

int rp_AcqStop() {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_Stop(RP_CH_1);
}

int rp_AcqStopCh(rp_channel_t channel) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_Stop(channel);
    } else if (g_split_trig_function_pass) {
        return rp_AcqStop();
    }

    return RP_NOTS;
}

int rp_AcqReset() {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    ECHECK(acq_SetDefaultAll())
    return acq_ResetFpga();
}

int rp_AcqResetCh(rp_channel_t channel) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_Reset(channel);
    } else if (g_split_trig_function_pass) {
        return rp_AcqReset();
    }

    return RP_NOTS;
}

int rp_AcqResetFpga() {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_ResetFpga();
}

int rp_AcqUnlockTrigger() {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetUnlockTrigger(RP_CH_1);
}

int rp_AcqUnlockTriggerCh(rp_channel_t channel) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_SetUnlockTrigger(channel);
    } else if (g_split_trig_function_pass) {
        return rp_AcqUnlockTrigger();
    }
    return RP_NOTS;
}

int rp_AcqGetUnlockTrigger(bool* state) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetUnlockTrigger(RP_CH_1, state);
}

int rp_AcqGetUnlockTriggerCh(rp_channel_t channel, bool* state) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_GetUnlockTrigger(channel, state);
    } else if (g_split_trig_function_pass) {
        return rp_AcqGetUnlockTrigger(state);
    }

    return RP_NOTS;
}
int rp_AcqSetIntMask(rp_int_mode_t mode, bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetIntMask(mode, enable);
}

int rp_AcqGetIntMask(rp_int_mode_t mode, bool* enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetIntMask(mode, enable);
}

int rp_AcqSetIntMaskCh(rp_channel_t channel, rp_int_mode_t mode, bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_SetIntMaskCh(channel, mode, enable);
}

int rp_AcqGetIntMaskCh(rp_channel_t channel, rp_int_mode_t mode, bool* enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetIntMaskCh(channel, mode, enable);
}

int rp_AcqIntTriggerRead(int timeout) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_IntTriggerRead(timeout);
}

int rp_AcqIntFillRead(int timeout) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_IntFullRead(timeout);
}

int rp_AcqIntTriggerReadCh(rp_channel_t channel, int timeout) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_IntTriggerReadCh(channel, timeout);
    } else if (g_split_trig_function_pass) {
        return rp_AcqIntTriggerRead(timeout);
    }
    return RP_NOTS;
}

int rp_AcqIntFillReadCh(rp_channel_t channel, int timeout) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQCh(g_acqMutexCh[channel]);
        return acq_IntFullReadCh(channel, timeout);
    } else if (g_split_trig_function_pass) {
        return rp_AcqIntFillRead(timeout);
    }
    return RP_NOTS;
}

uint32_t rp_AcqGetNormalizedDataPos(uint32_t pos) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetNormalizedDataPos(pos);
}

int rp_AcqGetDataPosRaw(rp_channel_t channel, uint32_t start_pos, uint32_t end_pos, int16_t* buffer, uint32_t* buffer_size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetDataPosRaw(channel, start_pos, end_pos, buffer, buffer_size);
}

int rp_AcqGetDataPosRawNP(rp_channel_t channel, uint32_t start_pos, uint32_t end_pos, int16_t* np_buffer, int buffer_size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t size = buffer_size;
    return acq_GetDataPosRaw(channel, start_pos, end_pos, np_buffer, &size);
}

int rp_AcqGetDataPosV(rp_channel_t channel, uint32_t start_pos, uint32_t end_pos, float* buffer, uint32_t* buffer_size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetDataPosV(channel, start_pos, end_pos, buffer, buffer_size);
}

int rp_AcqGetDataPosVNP(rp_channel_t channel, uint32_t start_pos, uint32_t end_pos, float* np_buffer, int buffer_size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t size = buffer_size;
    return acq_GetDataPosV(channel, start_pos, end_pos, np_buffer, &size);
}

int rp_AcqAxiGetMemoryRegion(uint32_t* _start, uint32_t* _size) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_axi_GetMemoryRegion(_start, _size);
}

int rp_AcqAxiGetEnable(rp_channel_t channel, bool* enable) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_axi_GetEnable(channel, enable);
}

int rp_AcqAxiGetBufferAddress(rp_channel_t channel, uint32_t* start, uint32_t* end) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_axi_GetBufferAddress(channel, start, end);
}

int rp_AcqAxiEnable(rp_channel_t channel, bool enable) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_Enable(channel, enable);
}

int rp_AcqGetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetDataRaw(channel, pos, size, buffer, false);
}

int rp_AcqGetDataRawNP(rp_channel_t channel, uint32_t pos, int16_t* np_buffer, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetDataRaw(channel, pos, &usize, np_buffer, false);
}

int rp_AcqGetDataRawWithCalib(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetDataRaw(channel, pos, size, buffer, true);
}

int rp_AcqGetDataRawWithCalibNP(rp_channel_t channel, uint32_t pos, int16_t* np_buffer, int buffer_size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t size = buffer_size;
    return acq_GetDataRaw(channel, pos, &size, np_buffer, true);
}

int rp_AcqAxiGetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetDataRaw(channel, pos, size, buffer);
}

int rp_AcqAxiGetDataRawDirect(rp_channel_t channel, uint32_t pos, uint32_t size, std::vector<std::span<int16_t>>* data) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetDataRawDirect(channel, pos, size, data);
}

int rp_AcqAxiGetDataRawNP(rp_channel_t channel, uint32_t pos, int16_t* np_buffer, int size) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_axi_GetDataRaw(channel, pos, &usize, np_buffer);
}

int rp_AcqGetData(uint32_t pos, buffers_t* out) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetData(pos, out);
}

int rp_AcqGetDataWithCorrection(uint32_t pos, uint32_t* size, int32_t offset, buffers_t* out) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetDataWithCorrection(pos, size, offset, out);
}

int rp_AcqGetOldestDataRaw(rp_channel_t channel, uint32_t* size, int16_t* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetOldestDataRaw(channel, size, buffer);
}

int rp_AcqGetOldestDataRawNP(rp_channel_t channel, int16_t* buff, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetOldestDataRaw(channel, &usize, buff);
}

int rp_AcqGetOldestDataRawWithCalib(rp_channel_t channel, uint32_t* size, int16_t* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetOldestDataRawWithCalib(channel, size, buffer);
}

int rp_AcqGetOldestDataRawWithCalibNP(rp_channel_t channel, int16_t* buff, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetOldestDataRawWithCalib(channel, &usize, buff);
}

int rp_AcqGetLatestDataRaw(rp_channel_t channel, uint32_t* size, int16_t* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetLatestDataRaw(channel, size, buffer);
}

int rp_AcqGetLatestDataRawNP(rp_channel_t channel, int16_t* np_buffer, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetLatestDataRaw(channel, &usize, np_buffer);
}

int rp_AcqGetLatestDataRawWithCalib(rp_channel_t channel, uint32_t* size, int16_t* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetLatestDataRawWithCalib(channel, size, buffer);
}

int rp_AcqGetLatestDataRawWithCalibNP(rp_channel_t channel, int16_t* np_buffer, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetLatestDataRawWithCalib(channel, &usize, np_buffer);
}

int rp_AcqGetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetDataV(channel, pos, size, buffer);
}

int rp_AcqGetDataVNP(rp_channel_t channel, uint32_t pos, float* np_buffer, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetDataV(channel, pos, &usize, np_buffer);
}

int rp_AcqAxiGetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetDataV(channel, pos, size, buffer);
}

int rp_AcqAxiGetDataVNP(rp_channel_t channel, uint32_t pos, float* np_buffer, int size) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_axi_GetDataV(channel, pos, &usize, np_buffer);
}

int rp_AcqGetOldestDataV(rp_channel_t channel, uint32_t* size, float* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetOldestDataV(channel, size, buffer);
}

int rp_AcqGetOldestDataVNP(rp_channel_t channel, float* np_buffer, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetOldestDataV(channel, &usize, np_buffer);
}

int rp_AcqGetLatestDataV(rp_channel_t channel, uint32_t* size, float* buffer) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetLatestDataV(channel, size, buffer);
}

int rp_AcqGetLatestDataVNP(rp_channel_t channel, float* np_buffer, int size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    uint32_t usize = size;
    return acq_GetLatestDataV(channel, &usize, np_buffer);
}

int rp_AcqGetBufSize(uint32_t* size) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetBufferSize(size);
}

int rp_AcqAxiSetBufferSamples(rp_channel_t channel, uint32_t address, uint32_t samples) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_SetBufferSamples(channel, address, samples);
}

int rp_AcqAxiSetBufferBytes(rp_channel_t channel, uint32_t address, uint32_t size) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_SetBufferBytes(channel, address, size);
}

int rp_AcqSetAC_DC(rp_channel_t channel, rp_acq_ac_dc_mode_t mode) {
    if (!rp_HPGetFastADCIsAC_DCOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_SetAC_DC(channel, mode);
}

int rp_AcqGetAC_DC(rp_channel_t channel, rp_acq_ac_dc_mode_t* status) {
    if (!rp_HPGetFastADCIsAC_DCOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetAC_DC(channel, status);
}

int rp_AcqSetInitTimestamp(uint64_t value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetInitTimestamp(value);
}

int rp_AcqGetTimestamp(rp_channel_t channel, uint64_t* value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetTimestamp(channel, value);
}

int rp_AcqSetBypassFilter(rp_channel_t channel, bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_SetEqFilterBypass(channel, enable);
}

int rp_AcqGetBypassFilter(rp_channel_t channel, bool* enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetEqFilterBypass(channel, enable);
}

int rp_AcqUpdateAcqFilter(rp_channel_t channel) {
    if (!rp_HPGetFastADCIsFilterPresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_UpdateAcqFilter(channel);
}

int rp_AcqGetFilterCalibValue(rp_channel_t channel, uint32_t* coef_aa, uint32_t* coef_bb, uint32_t* coef_kk, uint32_t* coef_pp) {
    if (!rp_HPGetFastADCIsFilterPresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetFilterCalibValue(channel, coef_aa, coef_bb, coef_kk, coef_pp);
}

int rp_AcqSetCalibInFPGA(rp_channel_t channel) {
    if (!rp_HPGetIsCalibInFPGAOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_SetCalibInFPGA(channel);
}

int rp_AcqGetCalibInFPGA(rp_channel_t channel, bool* state) {
    if (!rp_HPGetIsCalibInFPGAOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetCalibInFPGA(channel, state);
}

int rp_AcqSetExtTriggerDebouncerUs(double value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_SetExtTriggerDebouncerUs(value);
}

int rp_AcqGetExtTriggerDebouncerUs(double* value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return acq_GetExtTriggerDebouncerUs(value);
}

int rp_AcqGetExtTriggerDebouncerRaw(uint32_t* value) {
    if (value == NULL)
        return RP_EIPV;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    return osc_GetExtTriggerDebouncer(value);
}

int rp_AcqSetSplitTrigger(bool enable) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        return acq_SetSplitTriggerMode(enable);
    }
    return RP_NOTS;
}

int rp_AcqGetSplitTrigger(bool* state) {
    if (rp_HPGetFastADCIsSplitTriggerOrDefault()) {
        std::shared_lock lock(g_initMutex);
        std::lock_guard lockACQ(g_acqMutex);
        return acq_GetSplitTriggerMode(state);
    }

    return RP_NOTS;
}

int rp_AcqSetSplitTriggerPass(bool enable) {
    g_split_trig_function_pass = enable;
    return RP_OK;
}

int rp_AcqGetSplitTriggerPass(bool* state) {
    *state = g_split_trig_function_pass;
    return RP_OK;
}

int rp_AcqSetOffset(rp_channel_t channel, float value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_SetOffset(channel, value);
}

int rp_AcqGetOffset(rp_channel_t channel, float* value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_GetOffset(channel, value);
}

int rp_AcqAxiSetOffset(rp_channel_t channel, float value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_SetOffset(channel, value);
}

int rp_AcqAxiGetOffset(rp_channel_t channel, float* value) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockACQ(g_acqMutex);
    std::lock_guard lockACQCh(g_acqMutexCh[channel]);
    return acq_axi_GetOffset(channel, value);
}

/**
* Generate methods
*/

int rp_GenSetUseLastSample(rp_channel_t channel, bool enable) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setUseLastSample(channel, enable);
}

int rp_GenGetUseLastSample(rp_channel_t channel, bool* enable) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getUseLastSample(channel, enable);
}

int rp_GenBurstLastValue(rp_channel_t channel, float amlitude) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setBurstLastValue(channel, amlitude);
}

int rp_GenGetBurstLastValue(rp_channel_t channel, float* amlitude) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getBurstLastValue(channel, amlitude);
}

int rp_GenSetInitGenValue(rp_channel_t channel, float amlitude) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setInitGenValue(channel, amlitude);
}

int rp_GenGetInitGenValue(rp_channel_t channel, float* amlitude) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getInitGenValue(channel, amlitude);
}

int rp_GenReset() {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_SetDefaultValues();
}

int rp_GenOutDisable(rp_channel_t channel) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_Disable(channel);
}

int rp_GenOutEnable(rp_channel_t channel) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_Enable(channel);
}

int rp_GenOutIsEnabled(rp_channel_t channel, bool* value) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_IsEnable(channel, value);
}

int rp_GenSetAmplitudeAndOffsetOrigin(rp_channel_t channel) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setAmplitudeAndOffsetOrigin(channel);
}

int rp_GenAmp(rp_channel_t channel, float amplitude) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setAmplitude(channel, amplitude);
}

int rp_GenGetAmp(rp_channel_t channel, float* amplitude) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getAmplitude(channel, amplitude);
}

int rp_GenOffset(rp_channel_t channel, float offset) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setOffset(channel, offset);
}

int rp_GenGetOffset(rp_channel_t channel, float* offset) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getOffset(channel, offset);
}

int rp_GenFreq(rp_channel_t channel, float frequency) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setFrequency(channel, frequency);
}

int rp_GenFreqDirect(rp_channel_t channel, float frequency) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setFrequencyDirect(channel, frequency);
}

int rp_GenGetFreq(rp_channel_t channel, float* frequency) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getFrequency(channel, frequency);
}

int rp_GenSweepStartFreq(rp_channel_t channel, float frequency) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setSweepStartFrequency(channel, frequency);
}

int rp_GenGetSweepStartFreq(rp_channel_t channel, float* frequency) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getSweepStartFrequency(channel, frequency);
}

int rp_GenSweepEndFreq(rp_channel_t channel, float frequency) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setSweepEndFrequency(channel, frequency);
}

int rp_GenGetSweepEndFreq(rp_channel_t channel, float* frequency) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getSweepEndFrequency(channel, frequency);
}

int rp_GenPhase(rp_channel_t channel, float phase) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setPhase(channel, phase);
}

int rp_GenGetPhase(rp_channel_t channel, float* phase) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getPhase(channel, phase);
}

int rp_GenWaveform(rp_channel_t channel, rp_waveform_t type) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setWaveform(channel, type);
}

int rp_GenGetWaveform(rp_channel_t channel, rp_waveform_t* type) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getWaveform(channel, type);
}

int rp_GenGetWaveformDataV(rp_channel_t channel, const std::vector<float>** data) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getWaveformDataV(channel, data);
}

int rp_GenSweepMode(rp_channel_t channel, rp_gen_sweep_mode_t mode) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setSweepMode(channel, mode);
}

int rp_GenGetSweepMode(rp_channel_t channel, rp_gen_sweep_mode_t* mode) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getSweepMode(channel, mode);
}

int rp_GenSweepDir(rp_channel_t channel, rp_gen_sweep_dir_t mode) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setSweepDir(channel, mode);
}

int rp_GenGetSweepDir(rp_channel_t channel, rp_gen_sweep_dir_t* mode) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getSweepDir(channel, mode);
}

int rp_GenArbWaveform(rp_channel_t channel, float* waveform, int size) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setArbWaveform(channel, waveform, (uint32_t)size);
}

int rp_GenArbWaveformNP(rp_channel_t channel, float* waveform, int size) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setArbWaveform(channel, waveform, (uint32_t)size);
}

int rp_GenGetArbWaveform(rp_channel_t channel, float* waveform, int size, uint32_t* size_out) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    *size_out = size;
    return gen_getArbWaveform(channel, waveform, size_out);
}

int rp_GenGetArbWaveformNP(rp_channel_t channel, float* waveform, int size, uint32_t* size_out) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    *size_out = size;
    return gen_getArbWaveform(channel, waveform, size_out);
}

int rp_GenDutyCycle(rp_channel_t channel, float ratio) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setDutyCycle(channel, ratio);
}

int rp_GenRiseTime(rp_channel_t channel, float time) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setRiseTime(channel, time);
}

int rp_GenGetRiseTime(rp_channel_t channel, float* time) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getRiseTime(channel, time);
}

int rp_GenFallTime(rp_channel_t channel, float time) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setFallTime(channel, time);
}

int rp_GenGetFallTime(rp_channel_t channel, float* time) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getFallTime(channel, time);
}

int rp_GenGetDutyCycle(rp_channel_t channel, float* ratio) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getDutyCycle(channel, ratio);
}

int rp_GenMode(rp_channel_t channel, rp_gen_mode_t mode) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setGenMode(channel, mode);
}

int rp_GenGetMode(rp_channel_t channel, rp_gen_mode_t* mode) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getGenMode(channel, mode);
}

int rp_GenBurstCount(rp_channel_t channel, int num) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setBurstCount(channel, num);
}

int rp_GenGetBurstCount(rp_channel_t channel, int* num) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getBurstCount(channel, num);
}

int rp_GenBurstRepetitions(rp_channel_t channel, int repetitions) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setBurstRepetitions(channel, repetitions);
}

int rp_GenGetBurstRepetitions(rp_channel_t channel, int* repetitions) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getBurstRepetitions(channel, repetitions);
}

int rp_GenBurstPeriod(rp_channel_t channel, float period) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setBurstPeriod(channel, period);
}

int rp_GenGetBurstPeriod(rp_channel_t channel, float* period) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getBurstPeriod(channel, period);
}

int rp_GenBurstPeriodD(rp_channel_t channel, double period) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setBurstPeriodD(channel, period);
}

int rp_GenGetBurstPeriodD(rp_channel_t channel, double* period) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getBurstPeriodD(channel, period);
}

int rp_GenBurstPeriodTicks(rp_channel_t channel, uint32_t ticks) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setBurstPeriodTicks(channel, ticks);
}

int rp_GenGetBurstPeriodTicks(rp_channel_t channel, uint32_t* ticks) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getBurstPeriodTicks(channel, ticks);
}

int rp_GenTriggerSource(rp_channel_t channel, rp_trig_src_t src) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setTriggerSource(channel, src);
}

int rp_GenGetTriggerSource(rp_channel_t channel, rp_trig_src_t* src) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getTriggerSource(channel, src);
}

int rp_GenTriggerOnly(rp_channel_t channel) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_TriggerOnly(channel);
}

int rp_GenTriggerOnlyBoth() {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_TriggerOnlyBoth();
}

int rp_GenSynchronise() {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_TriggerSync();
}

int rp_GenResetTrigger(rp_channel_t channel) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_Trigger(channel);
}

int rp_GenResetChannelSM(rp_channel_t channel) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_ResetChannelSM(channel);
}

int rp_GenOutEnableSync(bool enable) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_EnableSync(enable);
}

int rp_SetEnableTempProtection(rp_channel_t channel, bool enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setEnableTempProtection(channel, enable);
}

int rp_GetEnableTempProtection(rp_channel_t channel, bool* enable) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getEnableTempProtection(channel, enable);
}

int rp_SetLatchTempAlarm(rp_channel_t channel, bool status) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setLatchTempAlarm(channel, status);
}

int rp_GetLatchTempAlarm(rp_channel_t channel, bool* status) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getLatchTempAlarm(channel, status);
}

int rp_GetRuntimeTempAlarm(rp_channel_t channel, bool* status) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getRuntimeTempAlarm(channel, status);
}

int rp_GenSetGainOut(rp_channel_t channel, rp_gen_gain_t mode) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setGainOut(channel, mode);
}

int rp_GenGetGainOut(rp_channel_t channel, rp_gen_gain_t* status) {
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getGainOut(channel, status);
}

int rp_GenSetExtTriggerDebouncerUs(double value) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_SetExtTriggerDebouncerUs(value);
}

int rp_GenGetExtTriggerDebouncerUs(double* value) {
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_GetExtTriggerDebouncerUs(value);
}

int rp_GenGetExtTriggerDebouncerRaw(uint32_t* value) {
    if (value == NULL)
        return RP_EIPV;
    if (!rp_HPIsFastDAC_PresentOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return generate_GetTriggerDebouncer(value);
}

int rp_GenSetLoadMode(rp_channel_t channel, rp_gen_load_mode_t mode) {
    if (!rp_HPGetIsDAC50OhmModeOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_setLoadMode(channel, mode);
}

int rp_GenGetLoadMode(rp_channel_t channel, rp_gen_load_mode_t* mode) {
    if (!rp_HPGetIsDAC50OhmModeOrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_getLoadMode(channel, mode);
}

int rp_GenAxiGetMemoryRegion(uint32_t* _start, uint32_t* _size) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return acq_axi_GetMemoryRegion(_start, _size);
}

int rp_GenAxiSetEnable(rp_channel_t channel, bool state) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_SetEnable(channel, state);
}

int rp_GenAxiGetEnable(rp_channel_t channel, bool* state) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_GetEnable(channel, state);
}

int rp_GenAxiGetBufferAddress(rp_channel_t channel, uint32_t* start, uint32_t* end) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_GetBufferAddress(channel, start, end);
}

int rp_AxiGetUsedRanges(rp_axi_range_t* ranges, uint32_t* count) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    if (count == NULL)
        return RP_EOOR;
    const uint32_t room = *count;
    uint32_t used = 0;
    auto add = [&](rp_axi_user_t user, int channel, uint32_t start, uint32_t end) {
        if (ranges != NULL && used < room) {
            ranges[used] = {user, (rp_channel_t)channel, start, end};
        }
        ++used;
    };
    std::shared_lock lock(g_initMutex);
    {
        std::lock_guard lockACQ(g_acqMutex);
        for (int ch = 0; ch < rp_HPGetFastADCChannelsCountOrDefault(); ++ch) {
            bool on = false;
            ECHECK(acq_axi_GetEnable((rp_channel_t)ch, &on))
            if (on) {
                uint32_t start = 0, end = 0;
                ECHECK(acq_axi_GetBufferAddress((rp_channel_t)ch, &start, &end))
                add(RP_AXI_USER_ACQ, ch, start, end);
            }
        }
    }
    if (rp_HPIsFastDAC_PresentOrDefault()) {
        std::lock_guard lockGEN(g_genMutex);
        for (int ch = 0; ch < rp_HPGetFastDACChannelsCountOrDefault(); ++ch) {
            bool on = false;
            ECHECK(gen_axi_GetEnable((rp_channel_t)ch, &on))
            if (on) {
                uint32_t start = 0, end = 0;
                ECHECK(gen_axi_GetBufferAddress((rp_channel_t)ch, &start, &end))
                add(RP_AXI_USER_GEN, ch, start, end);
            }
        }
    }
    *count = used;
    return used > room ? RP_EOOR : RP_OK;
}

int rp_GenAxiReserveMemory(rp_channel_t channel, uint32_t start, uint32_t end) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_ReserveMemory(channel, start, end);
}

int rp_GenAxiReleaseMemory(rp_channel_t channel) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_ReleaseMemory(channel);
}

int rp_GenAxiSetDecimationFactor(rp_channel_t channel, uint32_t decimation) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_SetDecimation(channel, decimation);
}

int rp_GenAxiGetDecimationFactor(rp_channel_t channel, uint32_t* decimation) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_GetDecimation(channel, decimation);
}

int rp_GenAxiWriteWaveform(rp_channel_t channel, float* np_buffer, int size) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_WriteWaveform(channel, np_buffer, size);
}

int rp_GenAxiWriteWaveformOffset(rp_channel_t channel, uint32_t offset, float* np_buffer, int size) {
    if (!rp_HPGetIsDMAinv0_94OrDefault())
        return RP_NOTS;
    std::shared_lock lock(g_initMutex);
    std::lock_guard lockGEN(g_genMutex);
    return gen_axi_WriteWaveform(channel, offset, np_buffer, size);
}

int rp_EnableDebugReg() {
    cmn_enableDebugReg();
    return RP_OK;
}

buffers_t* rp_createBuffer(uint8_t maxChannels, uint32_t length, bool initInt16, bool initDouble, bool initFloat) {
    if (maxChannels > 4) {
        ERROR_LOG("The number of channels is more than allowed");
        return NULL;
    }

    buffers_t* b = (buffers_t*)malloc(sizeof(buffers_t));
    if (b == NULL)
        return NULL;
    b->channels = maxChannels;
    b->size = length;
    b->use_calib_for_raw = true;
    b->use_calib_for_volts = true;

    bool NeedFree = false;
    for (int i = 0; i < 4; i++) {
        b->ch_d[i] = NULL;
        b->ch_f[i] = NULL;
        b->ch_i[i] = NULL;
        if (initInt16 && i < maxChannels) {
            b->ch_i[i] = (int16_t*)malloc(length * sizeof(int16_t));
            if (b->ch_i[i] == NULL) {
                NeedFree = true;
                break;
            }
        }
        if (initDouble && i < maxChannels) {
            b->ch_d[i] = (double*)malloc(length * sizeof(double));
            if (b->ch_d[i] == NULL) {
                NeedFree = true;
                break;
            }
        }
        if (initFloat && i < maxChannels) {
            b->ch_f[i] = (float*)malloc(length * sizeof(float));
            if (b->ch_f[i] == NULL) {
                NeedFree = true;
                break;
            }
        }
    }

    if (NeedFree) {
        rp_deleteBuffer(b);
        free(b);
        return NULL;
    }
    return b;
}

void rp_deleteBuffer(buffers_t* _in_buffer) {
    for (int i = 0; i < 4; i++) {
        free(_in_buffer->ch_d[i]);
        free(_in_buffer->ch_f[i]);
        free(_in_buffer->ch_i[i]);
    }
    _in_buffer->size = 0;
}

int rp_SetExternalTriggerLevel(float value) {
    if (rp_HPGetIsExternalTriggerLevelPresentOrDefault()) {
        float fullScale = rp_HPGetIsExternalTriggerFullScaleOrDefault();
        bool is_signed = rp_HPGetIsExternalTriggerIsSignedOrDefault();
        float min = (is_signed ? -fullScale : 0);
        if (value < min || value > fullScale) {
            ERROR_LOG("Value out of range %f. Min %f Max %f", value, min, fullScale)
            return RP_EOOR;
        }
        int ret = rp_setExtTriggerLevel(value);
        switch (ret) {
            case RP_I2C_EOOR:
                return RP_EOOR;
            case RP_I2C_EFRB:
                return RP_EFRB;
            case RP_I2C_EFWB:
                return RP_EFWB;
            case RP_I2C_OK: {
                g_ext_trig_trash = value;
                return RP_OK;
            }
            default:
                return RP_EOOR;
        }
    }

    return RP_NOTS;
}

int rp_GetExternalTriggerLevel(float* value) {
    if (rp_HPGetIsExternalTriggerLevelPresentOrDefault()) {
        *value = g_ext_trig_trash;
        return RP_OK;
    }

    return RP_NOTS;
}
