/**
 * $Id: $
 *
 * @brief Red Pitaya library Acquire signal handler implementation
 *
 * @Author Red Pitaya
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "acq_handler.h"
#include "axi_manager.h"
#include "common.h"
#include "convert.hpp"
#include "oscilloscope.h"

#include "rp-i2c-max7311-c.h"
#include "rp-i2c-mcp47x6-c.h"
#include "rp_hw_calib.h"

#define CHECK_CHANNEL                                                                       \
    uint8_t channels_rp_HPGetFastADCChannelsCount = 0;                                      \
    if (rp_HPGetFastADCChannelsCount(&channels_rp_HPGetFastADCChannelsCount) != RP_HP_OK) { \
        ERROR_LOG("Can't get fast ADC channels count");                                     \
        return RP_NOTS;                                                                     \
    }                                                                                       \
    if (channel >= channels_rp_HPGetFastADCChannelsCount) {                                 \
        ERROR_LOG("Channel is larger than allowed");                                        \
        return RP_NOTS;                                                                     \
    }

uint32_t axi_ch_buffer_size_in_samples[4] = {0, 0, 0, 0};

static void acq_axi_ClearBuffer(rp_channel_t channel, uint32_t start);

/* @brief Trig. reg. value offset when set to 0 */
static const int32_t TRIG_DELAY_ZERO_OFFSET = ADC_BUFFER_SIZE / 2;

/* @brief Currently set Gain state */
static rp_pinState_t gain_ch[4] = {RP_LOW, RP_LOW, RP_LOW, RP_LOW};

static bool is_calib_fpga_ch[4] = {false, false, false, false};

/* @brief Currently set AC/DC state */
static rp_acq_ac_dc_mode_t power_mode_ch[4] = {RP_DC, RP_DC, RP_DC, RP_DC};

/* @brief Determines whether TriggerDelay was set in time or sample units */
static bool triggerDelayInNs = false;

rp_acq_trig_src_t last_trig_src = RP_TRIG_SRC_DISABLED;

float ch_hyst[4] = {0.005, 0.005, 0.005, 0.005};
float ch_trash[4] = {0.005, 0.005, 0.005, 0.005};
float ch_offset_input[4] = {0, 0, 0, 0};
float ch_offset_input_axi[4] = {0, 0, 0, 0};

static bool g_split_mode = false;

/*----------------------------------------------------------------------------*/
/**
 * @brief Converts time in [ns] to ADC samples
 *
 *
 * @param[in] time time, specified in [ns]
 * @retval int number of ADC samples
 */
static uint32_t cnvTimeToSmpls(rp_channel_t channel, int64_t time_ns) {
    /* Calculate sampling period (including decimation) */

    uint32_t decimation;
    acq_GetDecimationFactor(channel, &decimation);
    double sp = 0;

    if (acq_GetADCSamplePeriod(&sp) != RP_OK) {
        return 0;
    }

    int64_t smpl_p = (sp * (int64_t)decimation);
    return (int32_t)round((double)time_ns / smpl_p);
}

/*----------------------------------------------------------------------------*/
/**
 * @brief Converts ADC samples to time in [ns]
 *
 *
 * @param[in] samples, number of ADC samples
 * @retval int time, specified in [ns]
 */
static int64_t cnvSmplsToTime(rp_channel_t channel, int32_t samples) {
    /* Calculate time (including decimation) */

    uint32_t decimation;
    acq_GetDecimationFactor(channel, &decimation);

    double sp = 0;
    if (acq_GetADCSamplePeriod(&sp) != RP_OK) {
        return 0;
    }

    return (int64_t)samples * sp * (int32_t)decimation;
}

static int setEqFilters(rp_channel_t channel) {
    bool is_filter = false;
    if (rp_HPGetFastADCIsFilterPresent(&is_filter) != RP_HP_OK) {
        return RP_EOOR;
    }

    if (is_filter == false) {
        return RP_EUF;
    }

    rp_pinState_t gain;
    if (acq_GetGain(channel, &gain) != RP_OK) {
        return RP_EOOR;
    }

    CHECK_CHANNEL

    channel_filter_t filter;
    switch (gain) {
        case RP_LOW: {
            if (rp_CalibGetFastADCFilter(convertCh(channel), &filter) != RP_HW_CALIB_OK) {
                return RP_EOOR;
            }
            break;
        }
        case RP_HIGH: {
            if (rp_CalibGetFastADCFilter_1_20(convertCh(channel), &filter) != RP_HW_CALIB_OK) {
                return RP_EOOR;
            }
            break;
        }
        default: {
            return RP_EOOR;
        }
    }

    // Update equalization filter with default coefficients
    if (channel == RP_CH_1) {
        return osc_SetEqFiltersChA(filter.aa, filter.bb, filter.kk, filter.pp);
    }

    if (channel == RP_CH_2) {
        return osc_SetEqFiltersChB(filter.aa, filter.bb, filter.kk, filter.pp);
    }

    if (channel == RP_CH_3) {
        return osc_SetEqFiltersChC(filter.aa, filter.bb, filter.kk, filter.pp);
    }

    if (channel == RP_CH_4) {
        return osc_SetEqFiltersChD(filter.aa, filter.bb, filter.kk, filter.pp);
    }

    return RP_EOOR;
}

static int setCalibInFPGA(rp_channel_t channel) {

    auto setState = [channel](bool state) {
        switch (channel) {
            case RP_CH_1: {
                is_calib_fpga_ch[0] = state;
                return RP_OK;
            }

            case RP_CH_2: {
                is_calib_fpga_ch[1] = state;
                return RP_OK;
            }

            case RP_CH_3: {
                is_calib_fpga_ch[2] = state;
                return RP_OK;
            }

            case RP_CH_4: {
                is_calib_fpga_ch[3] = state;
                return RP_OK;
            }

            default:
                break;
        }
        return RP_EOOR;
    };

    bool is_fpga = false;
    if (rp_HPGetIsCalibInFPGA(&is_fpga) != RP_HP_OK) {
        return RP_EOOR;
    }

    uint8_t calib_id = 0;
    if (rp_GetCalibrationVersion(&calib_id) != RP_HW_CALIB_OK) {
        return RP_EOOR;
    }

    bool is16BitMode = false;
    acq_Get16BitMode(&is16BitMode);  // Ignore return result

    if (is_fpga && calib_id >= RP_HW_PACK_ID_V6) {
        rp_pinState_t mode;
        rp_acq_ac_dc_mode_t power_mode;
        double gain = 1;
        int32_t offset = 0;

        if (acq_GetGain(channel, &mode) != RP_OK) {
            return RP_EOOR;
        }
        if (acq_GetAC_DC(channel, &power_mode) != RP_OK) {
            return RP_EOOR;
        }

        int ret = 0;

        switch (mode) {
            case RP_LOW:
                ret |= rp_CalibGetFastADCCalibValue(convertCh(channel), convertPower(power_mode), &gain, &offset);
                break;

            case RP_HIGH:
                ret |= rp_CalibGetFastADCCalibValue_1_20(convertCh(channel), convertPower(power_mode), &gain, &offset);
                break;

            default:
                ERROR_LOG("Unknown mode: %d", mode);
                return RP_EOOR;
                break;
        }

        if (ret != RP_HW_CALIB_OK) {
            ERROR_LOG("Get calibaration: %d", ret);
            return RP_EOOR;
        }

        ret |= osc_SetCalibGainInFPGA(channel, gain);
        ret |= osc_SetCalibOffsetInFPGA(channel, offset);
        if (ret == RP_OK) {
            ret |= setState(true);
        } else {
            ret |= setState(false);
        }
        return ret;

    } else {
        return setState(false);
    }

    return RP_EOOR;
}

/*----------------------------------------------------------------------------*/

int acq_SetSplitTriggerMode(bool enable) {
    g_split_mode = enable;
    return osc_SetSplitTriggerMode(enable);
}

int acq_GetSplitTriggerMode(bool* state) {
    return osc_GetSplitTriggerMode(state);
}

int acq_GetADCSamplePeriod(double* value) {
    *value = 0;
    uint32_t speed = 0;
    int ret = rp_HPGetBaseFastADCSpeedHz(&speed);
    if (ret == RP_HP_OK) {
        *value = (double)1e9 / speed;
    }
    return ret;
}

int acq_SetArmKeep(rp_channel_t channel, bool enable) {
    return osc_SetArmKeep(channel, enable);
}

int acq_GetArmKeep(rp_channel_t channel, bool* state) {
    return osc_GetArmKeep(channel, state);
}

int acq_Set16BitMode(bool enable) {
    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC channels count");
        return RP_NOTS;
    }
    for (int i = 0; i < channels; i++) {
        ECHECK(osc_Set16BitMode((rp_channel_t)i, enable))
    }
    return RP_OK;
}

int acq_Get16BitMode(bool* state) {
    return osc_Get16BitMode(RP_CH_1, state);
}

int acq_GetBufferFillState(rp_channel_t channel, bool* state) {
    return osc_GetBufferFillState(channel, state);
}

int acq_SetGain(rp_channel_t channel, rp_pinState_t state) {

    CHECK_CHANNEL

    rp_pinState_t* gain = &gain_ch[channel];

    // Read old values which are dependent on the gain...
    rp_pinState_t old_gain;
    float ch_thr, ch_hyst;
    int status = 0;
    old_gain = *gain;

    int ret = acq_GetChannelThreshold(channel, &ch_thr);
    if (ret != RP_OK) {
        ERROR_LOG("Error get threshold err: %d", ret);
        return ret;
    }

    ret = acq_GetChannelThresholdHyst(channel, &ch_hyst);
    if (ret != RP_OK) {
        fprintf(stderr, "[Error:acq_SetGain] Error get threshold hysteresis err: %d", ret);
        return ret;
    }

    bool is_attenuator = false;
    if (rp_HPGetIsAttenuatorControllerPresent(&is_attenuator) != RP_HP_OK) {
        ERROR_LOG("Error getting attenuator presence");
        return RP_EOOR;
    }
    if (is_attenuator) {
        if (channel != RP_CH_1 && channel != RP_CH_2) {
            ERROR_LOG("Attenuator control is only supported for channels 1 and 2, got channel %d", channel);
            return RP_EOOR;
        }

        int ch = (channel == RP_CH_1 ? RP_MAX7311_IN1 : RP_MAX7311_IN2);
        int att = (state == RP_LOW ? RP_ATTENUATOR_1_1 : RP_ATTENUATOR_1_20);
        status = rp_setAttenuator_C(ch, att);
    }

    if (status == RP_OK) {
        // Now update the gain
        *gain = state;
    }

    // And recalculate new values...
    status = acq_SetChannelThreshold(channel, ch_thr);
    if (status == RP_OK) {
        status = acq_SetChannelThresholdHyst(channel, ch_hyst);
    }

    // In case of an error, put old values back and report the error
    if (status != RP_OK) {
        *gain = old_gain;
        if (acq_SetChannelThreshold(channel, ch_thr) != RP_OK) {
            ERROR_LOG("Error setting threshold");
        }
        if (acq_SetChannelThresholdHyst(channel, ch_hyst) != RP_OK) {
            ERROR_LOG("Error setting threshold hysteresis");
        }
    } else {
        status = setEqFilters(channel);
        if (status == RP_EUF) {
            status = RP_OK;
        }
    }
    acq_SetCalibInFPGA(channel);
    return status;
}

int acq_GetGain(rp_channel_t channel, rp_pinState_t* state) {

    CHECK_CHANNEL

    *state = gain_ch[channel];
    return RP_OK;
}

int acq_GetGainV(rp_channel_t channel, float* voltage) {

    CHECK_CHANNEL

    if (gain_ch[channel] == RP_LOW) {
        return rp_HPGetFastADCGain(channel, RP_HP_ADC_GAIN_NORMAL, voltage);
    }

    if (gain_ch[channel] == RP_HIGH) {
        return rp_HPGetFastADCGain(channel, RP_HP_ADC_GAIN_HIGH, voltage);
    }

    return 0;
}

int acq_SetDecimation(rp_channel_t channel, rp_acq_decimation_t decimation) {
    int64_t time_ns = 0;

    if (triggerDelayInNs) {
        acq_GetTriggerDelayNs(channel, &time_ns);
    }
    const int ret = osc_SetDecimation(channel, (uint32_t)decimation);
    if (ret != RP_OK) {
        return ret;
    }
    // Now update trigger delay based on new decimation (logged, not returned: see acq_SetDecimationFactor)
    if (triggerDelayInNs && acq_SetTriggerDelayNs(channel, time_ns) != RP_OK) {
        ERROR_LOG("The trigger delay of %lld ns does not fit the decimation %u", (long long)time_ns, (unsigned)decimation);
    }
    return RP_OK;
}

int acq_GetDecimation(rp_channel_t channel, rp_acq_decimation_t* decimation) {
    uint32_t decimationVal;
    osc_GetDecimation(channel, &decimationVal);
    *decimation = (rp_acq_decimation_t)decimationVal;
    return RP_OK;
}

int acq_SetDecimationFactor(rp_channel_t channel, uint32_t decimation) {
    int64_t time_ns = 0;

    if (triggerDelayInNs) {
        acq_GetTriggerDelayNs(channel, &time_ns);
    }

    bool check = false;
    if (decimation == 1)
        check = true;
    if (decimation == 2)
        check = true;
    if (decimation == 4)
        check = true;
    if (decimation == 8)
        check = true;
    if (decimation >= 16 && decimation <= 65536)
        check = true;

    if (!check)
        return RP_EOOR;
    const int ret = osc_SetDecimation(channel, decimation);
    if (ret != RP_OK) {
        return ret;
    }
    // Now update trigger delay based on new decimation (the decimation is set: a delay the new
    // decimation can not give is logged, not returned)
    if (triggerDelayInNs && acq_SetTriggerDelayNs(channel, time_ns) != RP_OK) {
        ERROR_LOG("The trigger delay of %lld ns does not fit the decimation %u", (long long)time_ns, decimation);
    }
    return RP_OK;
}

int acq_GetDecimationFactor(rp_channel_t channel, uint32_t* decimation) {
    return osc_GetDecimation(channel, decimation);
}

int acq_ConvertFactorToDecimation(uint32_t factor, rp_acq_decimation_t* decimation) {
    switch (factor) {
        case RP_DEC_1:
            *decimation = RP_DEC_1;
            break;
        case RP_DEC_2:
            *decimation = RP_DEC_2;
            break;
        case RP_DEC_4:
            *decimation = RP_DEC_4;
            break;
        case RP_DEC_8:
            *decimation = RP_DEC_8;
            break;
        case RP_DEC_16:
            *decimation = RP_DEC_16;
            break;
        case RP_DEC_32:
            *decimation = RP_DEC_32;
            break;
        case RP_DEC_64:
            *decimation = RP_DEC_64;
            break;
        case RP_DEC_128:
            *decimation = RP_DEC_128;
            break;
        case RP_DEC_256:
            *decimation = RP_DEC_256;
            break;
        case RP_DEC_512:
            *decimation = RP_DEC_512;
            break;
        case RP_DEC_1024:
            *decimation = RP_DEC_1024;
            break;
        case RP_DEC_2048:
            *decimation = RP_DEC_2048;
            break;
        case RP_DEC_4096:
            *decimation = RP_DEC_4096;
            break;
        case RP_DEC_8192:
            *decimation = RP_DEC_8192;
            break;
        case RP_DEC_16384:
            *decimation = RP_DEC_16384;
            break;
        case RP_DEC_32768:
            *decimation = RP_DEC_32768;
            break;
        case RP_DEC_65536:
            *decimation = RP_DEC_65536;
            break;
        default:
            return RP_EOOR;
    }
    return RP_OK;
}

int acq_GetSamplingRateHz(rp_channel_t channel, float* sampling_rate) {
    float max_rate = 0;
    uint32_t speed = 0;
    int ret = rp_HPGetBaseFastADCSpeedHz(&speed);
    if (ret == RP_HP_OK) {
        max_rate = speed;
    } else {
        return RP_EOOR;
    }

    uint32_t decimation;
    acq_GetDecimationFactor(channel, &decimation);
    *sampling_rate = max_rate / (float)decimation;
    return RP_OK;
}

int acq_SetAveraging(rp_channel_t channel, bool enable) {
    return osc_SetAveraging(channel, enable);
}

int acq_GetAveraging(rp_channel_t channel, bool* enable) {
    return osc_GetAveraging(channel, enable);
}

int acq_SetTriggerSrc(rp_channel_t channel, rp_acq_trig_src_t source) {
    last_trig_src = source;
    return osc_SetTriggerSource(channel, source);
}

int acq_GetTriggerSrc(rp_channel_t channel, rp_acq_trig_src_t* source) {
    return osc_GetTriggerSource(channel, (uint32_t*)source);
}

int acq_GetTriggerState(rp_channel_t channel, rp_acq_trig_state_t* state) {
    bool stateB;
    osc_GetTriggerState(channel, &stateB);
    *state = stateB ? RP_TRIG_STATE_TRIGGERED : RP_TRIG_STATE_WAITING;
    return RP_OK;
}

int acq_SetTriggerDelay(rp_channel_t channel, int32_t decimated_data_num) {
    int32_t trig_dly;
    if (decimated_data_num < -TRIG_DELAY_ZERO_OFFSET) {
        trig_dly = 0;
    } else {
        trig_dly = decimated_data_num + TRIG_DELAY_ZERO_OFFSET;
    }
    // a delay before the start of the buffer (0 after the offset) is RP_EOOR of the lower layer
    const int ret = osc_SetTriggerDelay(channel, trig_dly);
    if (ret != RP_OK) {
        return ret;
    }
    triggerDelayInNs = false;
    return RP_OK;
}

int acq_SetTriggerDelayDirect(rp_channel_t channel, uint32_t decimated_data_num) {
    const int ret = osc_SetTriggerDelay(channel, decimated_data_num);
    if (ret != RP_OK) {
        return ret;
    }
    triggerDelayInNs = false;
    return RP_OK;
}

int acq_SetTriggerDelayNs(rp_channel_t channel, int64_t time_ns) {
    int32_t samples = cnvTimeToSmpls(channel, time_ns);
    const int ret = acq_SetTriggerDelay(channel, samples);
    if (ret != RP_OK) {
        return ret;
    }
    triggerDelayInNs = true;
    return RP_OK;
}

int acq_SetTriggerDelayNsDirect(rp_channel_t channel, uint64_t time_ns) {
    int32_t samples = cnvTimeToSmpls(channel, time_ns);
    const int ret = acq_SetTriggerDelayDirect(channel, samples);
    if (ret != RP_OK) {
        return ret;
    }
    triggerDelayInNs = true;
    return RP_OK;
}

int acq_GetTriggerDelay(rp_channel_t channel, int32_t* decimated_data_num) {
    uint32_t trig_dly;
    int r = osc_GetTriggerDelay(channel, &trig_dly);
    *decimated_data_num = (int32_t)trig_dly - TRIG_DELAY_ZERO_OFFSET;
    return r;
}

int acq_GetTriggerDelayDirect(rp_channel_t channel, uint32_t* decimated_data_num) {
    uint32_t trig_dly;
    int r = osc_GetTriggerDelay(channel, &trig_dly);
    *decimated_data_num = trig_dly;
    return r;
}

int acq_GetTriggerDelayNs(rp_channel_t channel, int64_t* time_ns) {
    int32_t samples;
    acq_GetTriggerDelay(channel, &samples);
    *time_ns = cnvSmplsToTime(channel, samples);
    return RP_OK;
}

int acq_GetTriggerDelayNsDirect(rp_channel_t channel, uint64_t* time_ns) {
    uint32_t samples;
    acq_GetTriggerDelayDirect(channel, &samples);
    *time_ns = cnvSmplsToTime(channel, samples);
    return RP_OK;
}

int acq_GetPreTriggerCounter(rp_channel_t channel, uint32_t* value) {
    bool is_split = false;
    acq_GetSplitTriggerMode(&is_split);
    if (is_split)
        return osc_GetPreTriggerCounter(channel, value);
    else
        return osc_GetPreTriggerCounter(RP_CH_1, value);
}

int acq_GetWritePointer(rp_channel_t channel, uint32_t* pos) {
    bool is_split = false;
    acq_GetSplitTriggerMode(&is_split);
    if (is_split)
        return osc_GetWritePointer(channel, pos);
    else
        return osc_GetWritePointer(RP_CH_1, pos);
}

int acq_GetWritePointerAtTrig(rp_channel_t channel, uint32_t* pos) {
    bool is_split = false;
    acq_GetSplitTriggerMode(&is_split);
    if (is_split)
        return osc_GetWritePointerAtTrig(channel, pos);
    else
        return osc_GetWritePointerAtTrig(RP_CH_1, pos);
}

int acq_SetTriggerLevel(rp_channel_trigger_t channel, float voltage) {

    switch (channel) {
        case RP_T_CH_1:
            return acq_SetChannelThreshold(RP_CH_1, voltage);
        case RP_T_CH_2:
            return acq_SetChannelThreshold(RP_CH_2, voltage);
        case RP_T_CH_3:
            return acq_SetChannelThreshold(RP_CH_3, voltage);
        case RP_T_CH_4:
            return acq_SetChannelThreshold(RP_CH_4, voltage);
        default:
            ERROR_LOG("Channel is larger than allowed: %d", channel);
    }
    return RP_NOTS;
}

int acq_GetTriggerLevel(rp_channel_trigger_t channel, float* voltage) {

    switch (channel) {
        case RP_T_CH_1:
            return acq_GetChannelThreshold(RP_CH_1, voltage);
        case RP_T_CH_2:
            return acq_GetChannelThreshold(RP_CH_2, voltage);
        case RP_T_CH_3:
            return acq_GetChannelThreshold(RP_CH_3, voltage);
        case RP_T_CH_4:
            return acq_GetChannelThreshold(RP_CH_4, voltage);
        default:
            ERROR_LOG("Channel is larger than allowed: %d", channel);
    }
    return RP_NOTS;
}

int acq_SetChannelThreshold(rp_channel_t channel, float voltage) {

    CHECK_CHANNEL

    float gainValue;
    float fullScale;
    rp_pinState_t mode;

    if (acq_GetGainV(channel, &gainValue) != RP_OK) {
        return RP_EOOR;
    }

    if (!gainValue) {
        return RP_EOOR;
    }

    if (rp_HPGetHWADCFullScale(&fullScale) != RP_OK) {
        return RP_EOOR;
    }

    if (acq_GetGain(channel, &mode) != RP_OK) {
        return RP_EOOR;
    }

    rp_acq_ac_dc_mode_t power_mode;
    if (acq_GetAC_DC(channel, &power_mode) != RP_OK) {
        return RP_EOOR;
    }

    double gain = 1;
    int32_t offset = 0;
    uint8_t bits = 0;
    bool is_sign = true;

    int ret = 0;
    ret |= rp_HPGetFastADCBits(&bits);
    ret |= rp_HPGetFastADCIsSigned(&is_sign);

    if (is_calib_fpga_ch[channel] == false) {
        switch (mode) {
            case RP_LOW:
                ret = rp_CalibGetFastADCCalibValue(convertCh(channel), convertPower(power_mode), &gain, &offset);
                break;

            case RP_HIGH:
                ret = rp_CalibGetFastADCCalibValue_1_20(convertCh(channel), convertPower(power_mode), &gain, &offset);
                break;

            default:
                ERROR_LOG("Unknown mode: %d", mode);
                return RP_EOOR;
                break;
        }
    }

    if (ret != RP_HW_CALIB_OK) {
        ERROR_LOG("Get calibaration: %d", ret);
        return RP_EOOR;
    }

    // clamped to the range of the input: fullScale at LV, fullScale * gain at HV (it was clamped to
    // fullScale, 1 V, at HV too)
    if (voltage / gainValue > fullScale) {
        voltage = fullScale * gainValue;
    }
    if (is_sign) {
        if (voltage / gainValue < -fullScale) {
            voltage = -fullScale * gainValue;
        }
    } else {
        if (voltage < 0) {
            voltage = 0;
        }
    }
    uint32_t cnt = cmn_convertToCnt(voltage / gainValue, bits, fullScale, is_sign, gain, offset);
    ch_trash[channel] = voltage;

    if (channel == RP_CH_1) {
        return osc_SetThresholdChA(cnt);
    }

    if (channel == RP_CH_2) {
        return osc_SetThresholdChB(cnt);
    }

    if (channel == RP_CH_3) {
        return osc_SetThresholdChC(cnt);
    }

    if (channel == RP_CH_4) {
        return osc_SetThresholdChD(cnt);
    }

    return RP_EOOR;
}

int acq_GetChannelThreshold(rp_channel_t channel, float* voltage) {

    CHECK_CHANNEL

    *voltage = ch_trash[channel];
    return RP_OK;
}

int acq_SetTriggerHyst(float voltage) {
    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        channels = 0;
    }

    if (channels > 0)
        acq_SetChannelThresholdHyst(RP_CH_1, voltage);
    if (channels > 1)
        acq_SetChannelThresholdHyst(RP_CH_2, voltage);
    if (channels > 2)
        acq_SetChannelThresholdHyst(RP_CH_3, voltage);
    if (channels > 3)
        acq_SetChannelThresholdHyst(RP_CH_4, voltage);
    return RP_OK;
}

int acq_GetTriggerHyst(float* voltage) {
    return acq_GetChannelThresholdHyst(RP_CH_1, voltage);
}

int acq_SetChannelThresholdHyst(rp_channel_t channel, float voltage) {

    CHECK_CHANNEL

    float fullScale;
    float gainValue;
    rp_pinState_t mode;

    if (acq_GetGainV(channel, &gainValue) != RP_OK) {
        return RP_EOOR;
    }

    if (!gainValue) {
        return RP_EOOR;
    }

    if (acq_GetGain(channel, &mode) != RP_OK) {
        return RP_EOOR;
    }

    if (rp_HPGetHWADCFullScale(&fullScale) != RP_OK) {
        return RP_EOOR;
    }

    if (fabs(voltage / gainValue) - fabs(fullScale) > FLOAT_EPS) {
        return RP_EOOR;
    }

    rp_acq_ac_dc_mode_t power_mode;
    if (acq_GetAC_DC(channel, &power_mode) != RP_OK) {
        return RP_EOOR;
    }

    double gain = 1;
    int32_t offset = 0;
    uint8_t bits = 0;
    bool is_sign = true;

    int ret = rp_HPGetFastADCBits(&bits);
    ret |= rp_HPGetFastADCIsSigned(&is_sign);

    if (is_calib_fpga_ch[channel] == false) {
        switch (mode) {
            case RP_LOW:
                ret = rp_CalibGetFastADCCalibValue(convertCh(channel), convertPower(power_mode), &gain, &offset);
                break;

            case RP_HIGH:
                ret = rp_CalibGetFastADCCalibValue_1_20(convertCh(channel), convertPower(power_mode), &gain, &offset);
                break;

            default:
                ERROR_LOG("Unknown mode: %d", mode);
                return RP_EOOR;
                break;
        }
    }

    if (ret != RP_HW_CALIB_OK) {
        ERROR_LOG("Get calibaration: %d", ret);
        return RP_EOOR;
    }

    // No need calib with offeset!!!
    uint32_t cnt = cmn_convertToCnt(voltage / gainValue, bits, fullScale, is_sign, gain, 0);
    ch_hyst[channel] = voltage;

    if (channel == RP_CH_1) {
        return osc_SetHysteresisChA(cnt);
    }

    if (channel == RP_CH_2) {
        return osc_SetHysteresisChB(cnt);
    }

    if (channel == RP_CH_3) {
        return osc_SetHysteresisChC(cnt);
    }

    if (channel == RP_CH_4) {
        return osc_SetHysteresisChD(cnt);
    }

    return RP_EOOR;
}

int acq_GetChannelThresholdHyst(rp_channel_t channel, float* voltage) {

    CHECK_CHANNEL

    *voltage = ch_hyst[channel];
    return RP_OK;
}

int acq_Start(rp_channel_t channel) {
    osc_WriteDataIntoMemory(channel, true);
    acq_SetUnlockTrigger(channel);
    return RP_OK;
}

int acq_Stop(rp_channel_t channel) {
    // The arm bit is a pulse: clearing it does not stop the FPGA. A trigger source that is still
    // armed would capture in the background later, so it is disarmed (a source that never fires);
    // the pointers and the data of a finished capture stay for the reads that follow a stop.
    // Only a reset (rp_AcqResetFpga) stops the writing of an untriggered capture.
    osc_SetTriggerSource(channel, 0);
    return osc_WriteDataIntoMemory(channel, false);
}

int acq_Reset(rp_channel_t channel) {
    // acq_SetSplitTriggerMode(false); // ??
    acq_SetDefault(channel);
    return osc_ResetWriteStateMachine(channel);
}

int acq_SetUnlockTrigger(rp_channel_t channel) {
    if (!g_split_mode) {
        acq_IntClearAll();
    } else {
        acq_IntClearAllCh(channel);
    }
    return osc_SetUnlockTrigger(channel);
}

int acq_GetUnlockTrigger(rp_channel_t channel, bool* state) {
    return osc_GetUnlockTrigger(channel, state);
}

int acq_ResetFpga() {
    return osc_ResetWriteStateMachine(RP_CH_1);
}

static const volatile uint32_t* getRawBuffer(rp_channel_t channel) {

    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC channels count");
        return NULL;
    }
    if (channel >= channels) {
        ERROR_LOG("Channel is larger than allowed");
        return NULL;
    }

    if (channel == RP_CH_1) {
        return osc_GetDataBufferChA();
    }

    if (channel == RP_CH_2) {
        return osc_GetDataBufferChB();
    }

    if (channel == RP_CH_3) {
        return osc_GetDataBufferChC();
    }

    if (channel == RP_CH_4) {
        return osc_GetDataBufferChD();
    }

    return NULL;
}

static uint32_t getSizeFromStartEndPos(uint32_t start_pos, uint32_t end_pos) {
    end_pos = acq_GetNormalizedDataPos(end_pos);
    start_pos = acq_GetNormalizedDataPos(start_pos);

    if (end_pos < start_pos) {
        end_pos += ADC_BUFFER_SIZE;
    }

    return end_pos - start_pos + 1;
}

int acq_SetInitTimestamp(uint64_t value) {
    return osc_SetInitTimestamp(value);
}

int acq_GetTimestamp(rp_channel_t channel, uint64_t* value) {

    CHECK_CHANNEL

    if (value == nullptr) {
        return RP_EIPV;
    }
    static double ts = cmn_GetSampleTimeNS();

    auto ret = osc_GetTimestamp(channel, value);
    if (ret == RP_OK) {
        *value = ((double)*value) * ts;
    } else {
        *value = 0;
    }
    return ret;
}

uint32_t acq_GetNormalizedDataPos(uint32_t pos) {
    return (pos % ADC_BUFFER_SIZE);
}

int acq_GetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer, bool use_calib) {

    CHECK_CHANNEL

    *size = MIN(*size, ADC_BUFFER_SIZE);

    const volatile uint32_t* raw_buffer = getRawBuffer(channel);

    if (!raw_buffer) {
        return RP_EOOR;
    }

    rp_pinState_t mode;

    if (acq_GetGain(channel, &mode) != RP_OK) {
        return RP_EOOR;
    }

    rp_acq_ac_dc_mode_t power_mode;
    if (acq_GetAC_DC(channel, &power_mode) != RP_OK) {
        return RP_EOOR;
    }

    bool is16BitEnable = false;
    acq_Get16BitMode(&is16BitEnable);
    uint32_t bitOffset = is16BitEnable ? cmn_CalculateBitShiftFor16BitMode() : 0;

    uint_gain_calib_t calib;
    uint8_t bits = 0;
    bool is_sign = false;
    int ret = rp_HPGetFastADCBits(&bits);
    ret |= rp_HPGetFastADCIsSigned(&is_sign);

    if (is_calib_fpga_ch[channel] == false) {
        switch (mode) {
            case RP_LOW:
                ret |= rp_CalibGetFastADCCalibValueI(convertCh(channel), convertPower(power_mode), &calib);
                break;

            case RP_HIGH:
                ret |= rp_CalibGetFastADCCalibValue_1_20I(convertCh(channel), convertPower(power_mode), &calib);
                break;

            default:
                ERROR_LOG("Unknown mode: %d", mode);
                return RP_EOOR;
                break;
        }
        calib.offset = calib.offset << bitOffset;
    } else {
        calib.base = 1;
        calib.gain = 1;
        calib.offset = 0;

        if (use_calib == false) {
            double fpga_gain = 0;
            int32_t fpga_offset = 0;

            if (osc_GetCalibGainInFPGA(channel, &fpga_gain) != RP_OK) {
                ERROR_LOG("Get calibaration: %d", ret);
                return RP_EOOR;
            };

            if (osc_GetCalibOffsetInFPGA(channel, &fpga_offset) != RP_OK) {
                ERROR_LOG("Get calibaration: %d", ret);
                return RP_EOOR;
            }

            if (fpga_gain != 1 || fpga_offset != 0) {
                ERROR_LOG("This mode is not supported. For this mode need reset calib to Zero in api.");
                return RP_NOTS;
            }
        }
    }

    if (ret != RP_HW_CALIB_OK) {
        ERROR_LOG("Get calibaration: %d", ret);
        return RP_EOOR;
    }

    uint32_t gain = use_calib ? calib.gain : 1;
    uint32_t g_base = use_calib ? calib.base : 1;
    int32_t offset = use_calib ? calib.offset : 0;
    bits = is16BitEnable ? 16 : bits;
    uint32_t mask = ((uint64_t)1 << bits) - 1;

    for (uint32_t i = 0; i < (*size); ++i) {
        uint32_t cnts = (raw_buffer[(pos + i) % ADC_BUFFER_SIZE]) & mask;
        if (is_sign)
            buffer[i] = cmn_CalibCntsSigned(cnts, bits, gain, g_base, offset);
        else
            buffer[i] = cmn_CalibCntsUnsigned(cnts, bits, gain, g_base, offset);
    }

    return RP_OK;
}

int acq_GetDataInBuffer(rp_channel_t channel, uint32_t pos, uint32_t* size, int32_t offset, buffers_t* out) {

    CHECK_CHANNEL

    *size = MIN(*size, ADC_BUFFER_SIZE);

    const volatile uint32_t* raw_buffer = getRawBuffer(channel);

    if (!raw_buffer) {
        return RP_EOOR;
    }

    rp_pinState_t mode;
    float fullScale;
    float gainValue;
    float offset_value;

    if (acq_GetOffset(channel, &offset_value) != RP_OK) {
        return RP_EOOR;
    }

    if (acq_GetGainV(channel, &gainValue) != RP_OK) {
        return RP_EOOR;
    }

    if (acq_GetGain(channel, &mode) != RP_OK) {
        return RP_EOOR;
    }

    rp_acq_ac_dc_mode_t power_mode;
    if (acq_GetAC_DC(channel, &power_mode) != RP_OK) {
        return RP_EOOR;
    }

    if (rp_HPGetHWADCFullScale(&fullScale) != RP_OK) {
        return RP_EOOR;
    }

    bool is16BitEnable = false;
    acq_Get16BitMode(&is16BitEnable);
    uint32_t bitOffset = is16BitEnable ? cmn_CalculateBitShiftFor16BitMode() : 0;

    bool is_need_raw = out->ch_i[channel] != NULL;
    bool is_need_vold_f = out->ch_f[channel] != NULL;
    bool is_need_vold_d = out->ch_d[channel] != NULL;

    uint_gain_calib_t calib;
    uint8_t bits = 0;

    bool is_sign = false;
    int ret = rp_HPGetFastADCBits(&bits);
    ret |= rp_HPGetFastADCIsSigned(&is_sign);

    if (is_calib_fpga_ch[channel] == false) {
        switch (mode) {
            case RP_LOW:
                ret |= rp_CalibGetFastADCCalibValueI(convertCh(channel), convertPower(power_mode), &calib);
                break;

            case RP_HIGH:
                ret |= rp_CalibGetFastADCCalibValue_1_20I(convertCh(channel), convertPower(power_mode), &calib);
                break;

            default:
                ERROR_LOG("Unknown mode: %d", mode);
                return RP_EOOR;
                break;
        }
        calib.offset = calib.offset << bitOffset;
    } else {
        calib.base = 1;
        calib.gain = 1;
        calib.offset = 0;

        if (((out->use_calib_for_raw == false) && is_need_raw) || ((out->use_calib_for_volts == false) && (is_need_vold_f || is_need_vold_d))) {
            double fpga_gain = 0;
            int32_t fpga_offset = 0;

            if (osc_GetCalibGainInFPGA(channel, &fpga_gain) != RP_OK) {
                ERROR_LOG("Get calibaration: %d", ret);
                return RP_EOOR;
            };

            if (osc_GetCalibOffsetInFPGA(channel, &fpga_offset) != RP_OK) {
                ERROR_LOG("Get calibaration: %d", ret);
                return RP_EOOR;
            }

            if (fpga_gain != 1 || fpga_offset != 0) {
                ERROR_LOG("This mode is not supported. For this mode need reset calib to Zero in api.");
                return RP_NOTS;
            }
        }
    }

    if (ret != RP_HW_CALIB_OK) {
        ERROR_LOG("Get calibaration: %d", ret);
        return RP_EOOR;
    }

    uint32_t gain_raw = out->use_calib_for_raw ? calib.gain : 1;
    uint32_t g_base_raw = out->use_calib_for_raw ? calib.base : 1;
    int32_t offset_raw = out->use_calib_for_raw ? calib.offset : 0;

    uint32_t gain_volt = out->use_calib_for_volts ? calib.gain : 1;
    uint32_t g_base_volt = out->use_calib_for_volts ? calib.base : 1;
    int32_t offset_volt = out->use_calib_for_volts ? calib.offset : 0;

    bits = is16BitEnable ? 16 : bits;
    uint32_t mask = ((uint64_t)1 << bits) - 1;

    int16_t* iPtr = out->ch_i[channel];
    float* fPtr = out->ch_f[channel];
    double* dPtr = out->ch_d[channel];
    if (iPtr == nullptr && fPtr == nullptr && dPtr == nullptr)
        return RP_OK;

    for (uint32_t i = 0; i < (*size); ++i) {
        uint32_t cnts = (raw_buffer[(pos + i + offset) % ADC_BUFFER_SIZE]) & mask;
        int32_t dataIndex = (i + offset + out->size) % out->size;
        if (is_need_raw) {
            if (is_sign)
                iPtr[dataIndex] = cmn_CalibCntsSigned(cnts, bits, gain_raw, g_base_raw, offset_raw);
            else
                iPtr[dataIndex] = cmn_CalibCntsUnsigned(cnts, bits, gain_raw, g_base_raw, offset_raw);
        }

        if (is_need_vold_d || is_need_vold_f) {
            float value = 0;
            if (is_sign)
                value = cmn_convertToVoltSigned(cnts, bits, fullScale, gain_volt, g_base_volt, offset_volt) * gainValue + offset_value;
            else
                value = cmn_convertToVoltUnsigned(cnts, bits, fullScale, gain_volt, g_base_volt, offset_volt) * gainValue + offset_value;
            if (is_need_vold_f)
                fPtr[dataIndex] = value;
            if (is_need_vold_d)
                dPtr[dataIndex] = value;
        }
    }

    return RP_OK;
}

int acq_GetData(uint32_t pos, buffers_t* out) {
    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        channels = 0;
    }

    bool fillData = false;
    out->size = MIN(out->size, ADC_BUFFER_SIZE);

    if (channels > 0) {
        uint32_t size = out->size;
        int ret = acq_GetDataInBuffer(RP_CH_1, pos, &size, 0, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (channels > 1) {
        uint32_t size = out->size;
        int ret = acq_GetDataInBuffer(RP_CH_2, pos, &size, 0, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (channels > 2) {
        uint32_t size = out->size;
        int ret = acq_GetDataInBuffer(RP_CH_3, pos, &size, 0, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (channels > 3) {
        uint32_t size = out->size;
        int ret = acq_GetDataInBuffer(RP_CH_4, pos, &size, 0, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (!fillData) {
        return RP_EOOR;
    }

    return RP_OK;
}

int acq_GetDataWithCorrection(uint32_t pos, uint32_t* size, int32_t offset, buffers_t* out) {
    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        channels = 0;
    }

    bool fillData = false;
    out->size = MIN(out->size, ADC_BUFFER_SIZE);
    *size = MIN(*size, out->size);

    if (channels > 0) {
        int ret = acq_GetDataInBuffer(RP_CH_1, pos, size, offset, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (channels > 1) {
        int ret = acq_GetDataInBuffer(RP_CH_2, pos, size, offset, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (channels > 2) {
        int ret = acq_GetDataInBuffer(RP_CH_3, pos, size, offset, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (channels > 3) {
        int ret = acq_GetDataInBuffer(RP_CH_4, pos, size, offset, out);
        if (ret != RP_OK) {
            return ret;
        }
        fillData = true;
    }

    if (!fillData) {
        return RP_EOOR;
    }

    return RP_OK;
}

int acq_GetDataPosRaw(rp_channel_t channel, uint32_t start_pos, uint32_t end_pos, int16_t* buffer, uint32_t* buffer_size) {

    CHECK_CHANNEL

    uint32_t size = getSizeFromStartEndPos(start_pos, end_pos);

    if (size > *buffer_size) {
        return RP_BTS;
    }

    *buffer_size = size;
    return acq_GetDataRaw(channel, start_pos, buffer_size, buffer, false);
}

/**
 * Use only when write pointer has stopped...
 */
int acq_GetOldestDataRaw(rp_channel_t channel, uint32_t* size, int16_t* buffer) {

    CHECK_CHANNEL

    uint32_t pos;

    acq_GetWritePointer(channel, &pos);
    pos++;

    return acq_GetDataRaw(channel, pos, size, buffer, false);
}

int acq_GetOldestDataRawWithCalib(rp_channel_t channel, uint32_t* size, int16_t* buffer) {

    CHECK_CHANNEL

    uint32_t pos;

    acq_GetWritePointer(channel, &pos);
    pos++;

    return acq_GetDataRaw(channel, pos, size, buffer, true);
}

int acq_GetLatestDataRaw(rp_channel_t channel, uint32_t* size, int16_t* buffer) {

    CHECK_CHANNEL

    *size = MIN(*size, ADC_BUFFER_SIZE);

    uint32_t pos;
    acq_GetWritePointer(channel, &pos);

    pos++;

    if ((*size) > pos) {
        pos += ADC_BUFFER_SIZE;
    }
    pos -= (*size);

    return acq_GetDataRaw(channel, pos, size, buffer, false);
}

int acq_GetLatestDataRawWithCalib(rp_channel_t channel, uint32_t* size, int16_t* buffer) {
    CHECK_CHANNEL

    *size = MIN(*size, ADC_BUFFER_SIZE);

    uint32_t pos;
    acq_GetWritePointer(channel, &pos);

    pos++;

    if ((*size) > pos) {
        pos += ADC_BUFFER_SIZE;
    }
    pos -= (*size);

    return acq_GetDataRaw(channel, pos, size, buffer, true);
}

int acq_GetDataVEx(rp_channel_t channel, uint32_t pos, uint32_t* size, void* in_buffer, bool is_float) {

    CHECK_CHANNEL

    *size = MIN(*size, ADC_BUFFER_SIZE);

    const volatile uint32_t* raw_buffer = getRawBuffer(channel);

    float fullScale;
    float gainValue;
    float offset;
    rp_pinState_t mode;

    if (acq_GetOffset(channel, &offset) != RP_OK) {
        return RP_EOOR;
    }

    if (acq_GetGainV(channel, &gainValue) != RP_OK) {
        return RP_EOOR;
    }

    if (rp_HPGetHWADCFullScale(&fullScale) != RP_OK) {
        return RP_EOOR;
    }

    if (acq_GetGain(channel, &mode) != RP_OK) {
        return RP_EOOR;
    }

    rp_acq_ac_dc_mode_t power_mode;
    if (acq_GetAC_DC(channel, &power_mode) != RP_OK) {
        return RP_EOOR;
    }

    bool is16BitEnable = false;
    acq_Get16BitMode(&is16BitEnable);
    uint32_t bitOffset = is16BitEnable ? cmn_CalculateBitShiftFor16BitMode() : 0;

    uint8_t bits = 0;
    uint_gain_calib_t calib;
    bool is_sign = true;

    int ret = rp_HPGetFastADCBits(&bits);
    ret |= rp_HPGetFastADCIsSigned(&is_sign);

    if (is_calib_fpga_ch[channel] == false) {
        switch (mode) {
            case RP_LOW:
                ret |= rp_CalibGetFastADCCalibValueI(convertCh(channel), convertPower(power_mode), &calib);
                break;

            case RP_HIGH:
                ret |= rp_CalibGetFastADCCalibValue_1_20I(convertCh(channel), convertPower(power_mode), &calib);
                break;

            default:
                ERROR_LOG("Unknown mode: %d", mode);
                return RP_EOOR;
                break;
        }
        calib.offset = calib.offset << bitOffset;
    } else {
        calib.base = 1;
        calib.gain = 1;
        calib.offset = 0;
    }

    if (ret != RP_HW_CALIB_OK) {
        ERROR_LOG("Get calibaration: %d", ret);
        return RP_EOOR;
    }

    float* buffer_f = is_float ? (float*)in_buffer : NULL;
    double* buffer_d = !is_float ? (double*)in_buffer : NULL;
    uint32_t cnts;

    bits = is16BitEnable ? 16 : bits;

    uint32_t mask = ((uint64_t)1 << bits) - 1;
    for (uint32_t i = 0; i < (*size); ++i) {
        cnts = raw_buffer[(pos + i) % ADC_BUFFER_SIZE] & mask;
        float value = cmn_convertToVoltSigned(cnts, bits, fullScale, calib.gain, calib.base, calib.offset) * gainValue + offset;
        if (buffer_f)
            buffer_f[i] = value;
        if (buffer_d)
            buffer_d[i] = value;
    }

    return RP_OK;
}

int acq_GetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) {
    return acq_GetDataVEx(channel, pos, size, buffer, true);
}

int acq_GetDataPosV(rp_channel_t channel, uint32_t start_pos, uint32_t end_pos, float* buffer, uint32_t* buffer_size) {

    CHECK_CHANNEL

    uint32_t size = getSizeFromStartEndPos(start_pos, end_pos);
    if (size > *buffer_size) {
        return RP_BTS;
    }
    *buffer_size = size;
    return acq_GetDataV(channel, start_pos, buffer_size, buffer);
}

/**
 * Use only when write pointer has stopped...
 */
int acq_GetOldestDataV(rp_channel_t channel, uint32_t* size, float* buffer) {

    CHECK_CHANNEL

    uint32_t pos;

    acq_GetWritePointer(channel, &pos);
    pos++;

    return acq_GetDataV(channel, pos, size, buffer);
}

int acq_GetLatestDataV(rp_channel_t channel, uint32_t* size, float* buffer) {

    CHECK_CHANNEL

    *size = MIN(*size, ADC_BUFFER_SIZE);

    uint32_t pos;
    acq_GetWritePointer(channel, &pos);

    pos = (pos + 1 - (*size)) % ADC_BUFFER_SIZE;

    return acq_GetDataV(channel, pos, size, buffer);
}

int acq_GetBufferSize(uint32_t* size) {
    *size = ADC_BUFFER_SIZE;
    return RP_OK;
}

int acq_SetDefaultAll() {
    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC channels count");
        return RP_NOTS;
    }
    acq_Set16BitMode(false);
    acq_SetSplitTriggerMode(false);
    for (int i = 0; i < channels; i++) {
        ECHECK(acq_SetDefault((rp_channel_t)i))
    }
    return RP_OK;
}

int acq_SetDefault(rp_channel_t channel) {
    CHECK_CHANNEL

    uint32_t start, size;
    axi_getOSReservedRegion(&start, &size);

    acq_SetCalibInFPGA(channel);

    acq_SetAveraging(channel, true);
    acq_SetTriggerSrc(channel, RP_TRIG_SRC_DISABLED);
    acq_SetArmKeep(channel, false);

    acq_SetTriggerDelay(channel, 0);
    acq_SetDecimation(channel, RP_DEC_1);
    acq_SetChannelThreshold(channel, 0.0);
    acq_SetChannelThresholdHyst(channel, 0.005);
    acq_SetGain(channel, RP_LOW);
    // The FPGA powers up with the equalization filter in the path. Leave it
    // bypassed unless an application asks for it.
    if (rp_HPGetFastADCIsFilterPresentOrDefault()) {
        acq_SetEqFilterBypass(channel, true);
    }
    acq_axi_Enable(channel, false);
    acq_axi_ClearBuffer(channel, start);
    acq_axi_SetTriggerDelay(channel, 1);

    if (rp_HPGetFastADCIsAC_DCOrDefault()) {
        acq_SetAC_DC(channel, RP_DC);
    }
    return RP_OK;
}

int acq_SetAC_DC(rp_channel_t channel, rp_acq_ac_dc_mode_t mode) {

    CHECK_CHANNEL

    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC channels count");
        return RP_NOTS;
    }

    if (channel >= channels && mode == RP_DC) {
        ERROR_LOG("Channel is larger than allowed");
        return RP_NOTS;
    }

    bool is_ac_dc = rp_HPGetFastADCIsAC_DCOrDefault();

    if (channel >= channels && mode == RP_AC && is_ac_dc) {
        ERROR_LOG("Channel is larger than allowed");
        return RP_NOTS;
    }

    rp_acq_ac_dc_mode_t* power_mode = &power_mode_ch[channel];
    int status = RP_NOTS;
    if (is_ac_dc) {
        int ch = (channel == RP_CH_1 ? RP_MAX7311_IN1 : RP_MAX7311_IN2);
        status = rp_setAC_DC_C(ch, mode == RP_DC ? RP_DC_MODE : RP_AC_MODE);
    }

    *power_mode = status == RP_OK ? mode : RP_DC;
    acq_SetCalibInFPGA(channel);
    return status;
}

int acq_GetAC_DC(rp_channel_t channel, rp_acq_ac_dc_mode_t* status) {

    CHECK_CHANNEL

    *status = power_mode_ch[channel];
    return RP_OK;
}

int acq_SetEqFilterBypass(rp_channel_t channel, bool enable) {

    CHECK_CHANNEL

    return osc_SetEqFilterBypass(channel, enable);
}

int acq_GetEqFilterBypass(rp_channel_t channel, bool* enable) {

    CHECK_CHANNEL

    return osc_GetEqFilterBypass(channel, enable);
}

int acq_UpdateAcqFilter(rp_channel_t channel) {

    CHECK_CHANNEL

    return setEqFilters(channel);
}

int acq_GetFilterCalibValue(rp_channel_t channel, uint32_t* coef_aa, uint32_t* coef_bb, uint32_t* coef_kk, uint32_t* coef_pp) {

    CHECK_CHANNEL

    if (channel == RP_CH_1) {
        return osc_GetEqFiltersChA(coef_aa, coef_bb, coef_kk, coef_pp);
    }
    if (channel == RP_CH_2) {
        return osc_GetEqFiltersChB(coef_aa, coef_bb, coef_kk, coef_pp);
    }
    if (channel == RP_CH_3) {
        return osc_GetEqFiltersChC(coef_aa, coef_bb, coef_kk, coef_pp);
    }
    if (channel == RP_CH_4) {
        return osc_GetEqFiltersChD(coef_aa, coef_bb, coef_kk, coef_pp);
    }
    return RP_EOOR;
}

int acq_SetCalibInFPGA(rp_channel_t channel) {

    CHECK_CHANNEL

    return setCalibInFPGA(channel);
}

int acq_GetCalibInFPGA(rp_channel_t channel, bool* state) {

    CHECK_CHANNEL

    *state = is_calib_fpga_ch[channel];

    return RP_OK;
}

int acq_SetExtTriggerDebouncerUs(double value) {
    if (!(value >= 0))  // NaN too
        return RP_EIPV;

    double sp = 0;
    int ret = acq_GetADCSamplePeriod(&sp);
    if (ret != RP_OK) {
        return ret;
    }
    // rounded, not cut (0.5 us is 62.5 clocks); checked before the conversion (a huge value would
    // wrap to 0 = off)
    const double ticks = round((value * 1000.0) / sp);
    if (!(ticks <= DEBAUNCER_MASK)) {  // the 20 bits of the register; inf too
        return RP_EIPV;
    }
    return osc_SetExtTriggerDebouncer((uint32_t)ticks);
}

int acq_GetExtTriggerDebouncerUs(double* value) {
    double sp = 0;
    int ret = acq_GetADCSamplePeriod(&sp);
    if (ret != RP_OK) {
        return ret;
    }
    uint32_t samples = 0;
    osc_GetExtTriggerDebouncer(&samples);
    *value = (samples * sp) / 1000.0;
    return RP_OK;
}

int acq_SetOffset(rp_channel_t channel, float voltage) {
    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            ch_offset_input[0] = voltage;
            break;
        case RP_CH_2:
            ch_offset_input[1] = voltage;
            break;
        case RP_CH_3:
            ch_offset_input[2] = voltage;
            break;
        case RP_CH_4:
            ch_offset_input[3] = voltage;
            break;
        default:
            return RP_EIPV;
    }
    return RP_OK;
}

int acq_GetOffset(rp_channel_t channel, float* voltage) {
    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            *voltage = ch_offset_input[0];
            break;
        case RP_CH_2:
            *voltage = ch_offset_input[1];
            break;
        case RP_CH_3:
            *voltage = ch_offset_input[2];
            break;
        case RP_CH_4:
            *voltage = ch_offset_input[3];
            break;
        default:
            return RP_EIPV;
    }
    return RP_OK;
}

int acq_SetIntMask(rp_int_mode_t mask, bool enable) {
    return osc_SetIntMask(mask, enable);
}

int acq_GetIntMask(rp_int_mode_t mask, bool* enable) {
    return osc_GetIntMask(mask, enable);
}

int acq_SetIntMaskCh(rp_channel_t channel, rp_int_mode_t mask, bool enable) {
    CHECK_CHANNEL
    return osc_SetIntMaskCh(channel, mask, enable);
}

int acq_GetIntMaskCh(rp_channel_t channel, rp_int_mode_t mask, bool* enable) {
    CHECK_CHANNEL
    return osc_GetIntMaskCh(channel, mask, enable);
}

int acq_IntUnmask() {
    osc_ClearInt();
    return osc_IntUnmask();
}

int acq_IntUnmaskCh(rp_channel_t channel) {
    CHECK_CHANNEL
    osc_ClearInt(channel);
    return osc_IntUnmaskCh(channel);
}

int acq_IntTriggerRead(uint64_t timeout) {
    return osc_IntTriggerRead(timeout);
}

int acq_IntFullRead(uint64_t timeout) {
    return osc_IntFullRead(timeout);
}

int acq_IntTriggerReadCh(rp_channel_t channel, uint64_t timeout) {
    CHECK_CHANNEL
    return osc_IntTriggerReadCh(channel, timeout);
}

int acq_IntFullReadCh(rp_channel_t channel, uint64_t timeout) {
    CHECK_CHANNEL
    return osc_IntFullReadCh(channel, timeout);
}

int acq_IntClearTrigger() {
    return osc_IntClearTrigger();
}

int acq_IntClearBufferFull() {
    return osc_IntClearBufferFull();
}

int acq_IntClearAll() {
    return osc_IntClearAll();
}

int acq_IntClearTriggerCh(rp_channel_t channel) {
    CHECK_CHANNEL
    return osc_IntClearTriggerCh(channel);
}

int acq_IntClearBufferFullCh(rp_channel_t channel) {
    CHECK_CHANNEL
    return osc_IntClearBufferFullCh(channel);
}

int acq_IntClearAllCh(rp_channel_t channel) {
    CHECK_CHANNEL
    return osc_IntClearAllCh(channel);
}

int acq_axi_SetOffset(rp_channel_t channel, float voltage) {
    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            ch_offset_input_axi[0] = voltage;
            break;
        case RP_CH_2:
            ch_offset_input_axi[1] = voltage;
            break;
        case RP_CH_3:
            ch_offset_input_axi[2] = voltage;
            break;
        case RP_CH_4:
            ch_offset_input_axi[3] = voltage;
            break;
        default:
            return RP_EIPV;
    }
    return RP_OK;
}

int acq_axi_GetOffset(rp_channel_t channel, float* voltage) {
    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            *voltage = ch_offset_input_axi[0];
            break;
        case RP_CH_2:
            *voltage = ch_offset_input_axi[1];
            break;
        case RP_CH_3:
            *voltage = ch_offset_input_axi[2];
            break;
        case RP_CH_4:
            *voltage = ch_offset_input_axi[3];
            break;
        default:
            return RP_EIPV;
    }
    return RP_OK;
}

int acq_axi_SetDecimationFactor(rp_channel_t channel, uint32_t decimation) {

    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC channels count");
        return RP_NOTS;
    }

    int64_t time_ns;

    if (triggerDelayInNs) {
        acq_axi_GetTriggerDelayNs(channel, &time_ns);
    }

    bool check = false;
    if (decimation == 1)
        check = true;
    if (decimation == 2)
        check = true;
    if (decimation == 4)
        check = true;
    if (decimation == 8)
        check = true;
    if (decimation >= 16 && decimation <= 65536)
        check = true;

    if (!check)
        return RP_EOOR;
    const int ret = osc_SetDecimation(channel, decimation);
    if (ret != RP_OK) {
        return ret;
    }
    // Now update trigger delay based on new decimation (logged, not returned: see acq_SetDecimationFactor)
    if (triggerDelayInNs && acq_axi_SetTriggerDelayNs(channel, time_ns) != RP_OK) {
        ERROR_LOG("The AXI trigger delay of %lld ns does not fit the decimation %u", (long long)time_ns, decimation);
    }

    return RP_OK;
}

int acq_axi_GetDecimationFactor(rp_channel_t channel, uint32_t* decimation) {
    return osc_GetDecimation(channel, decimation);
}

int acq_axi_GetBufferFillState(rp_channel_t channel, bool* state) {

    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            return osc_axi_GetBufferFillStateChA(state);
        case RP_CH_2:
            return osc_axi_GetBufferFillStateChB(state);
        case RP_CH_3:
            return osc_axi_GetBufferFillStateChC(state);
        case RP_CH_4:
            return osc_axi_GetBufferFillStateChD(state);
        default:
            return RP_EIPV;
    }
}

int acq_axi_SetTriggerDelay(rp_channel_t channel, int32_t decimated_data_num) {

    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            osc_axi_SetTriggerDelayChA(decimated_data_num);
            break;
        case RP_CH_2:
            osc_axi_SetTriggerDelayChB(decimated_data_num);
            break;
        case RP_CH_3:
            osc_axi_SetTriggerDelayChC(decimated_data_num);
            break;
        case RP_CH_4:
            osc_axi_SetTriggerDelayChD(decimated_data_num);
            break;
        default:
            return RP_EIPV;
    }
    triggerDelayInNs = false;
    return RP_OK;
}

int acq_axi_SetTriggerDelayNs(rp_channel_t channel, int64_t time_ns) {

    CHECK_CHANNEL

    int32_t samples = cnvTimeToSmpls(channel, time_ns);
    acq_axi_SetTriggerDelay(channel, samples);
    triggerDelayInNs = true;
    return RP_OK;
}

int acq_axi_GetTriggerDelay(rp_channel_t channel, int32_t* decimated_data_num) {

    CHECK_CHANNEL

    uint32_t trig_dly;
    int r;
    switch (channel) {
        case RP_CH_1:
            r = osc_axi_GetTriggerDelayChA(&trig_dly);
            break;
        case RP_CH_2:
            r = osc_axi_GetTriggerDelayChB(&trig_dly);
            break;
        case RP_CH_3:
            r = osc_axi_GetTriggerDelayChC(&trig_dly);
            break;
        case RP_CH_4:
            r = osc_axi_GetTriggerDelayChD(&trig_dly);
            break;
        default:
            return RP_EIPV;
    }
    *decimated_data_num = (int32_t)trig_dly;
    return r;
}

int acq_axi_GetTriggerDelayNs(rp_channel_t channel, int64_t* time_ns) {

    CHECK_CHANNEL

    int32_t samples;
    acq_axi_GetTriggerDelay(channel, &samples);
    *time_ns = cnvSmplsToTime(channel, samples);
    return RP_OK;
}

int acq_axi_GetWritePointer(rp_channel_t channel, uint32_t* pos) {

    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            return osc_axi_GetWritePointerChA(pos);
        case RP_CH_2:
            return osc_axi_GetWritePointerChB(pos);
        case RP_CH_3:
            return osc_axi_GetWritePointerChC(pos);
        case RP_CH_4:
            return osc_axi_GetWritePointerChD(pos);
        default:
            return RP_EIPV;
    }
}

int acq_axi_GetWritePointerAtTrig(rp_channel_t channel, uint32_t* pos) {

    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            return osc_axi_GetWritePointerAtTrigChA(pos);
        case RP_CH_2:
            return osc_axi_GetWritePointerAtTrigChB(pos);
        case RP_CH_3:
            return osc_axi_GetWritePointerAtTrigChC(pos);
        case RP_CH_4:
            return osc_axi_GetWritePointerAtTrigChD(pos);
        default:
            return RP_EIPV;
    }
}

int acq_axi_Enable(rp_channel_t channel, bool enable) {

    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            return osc_axi_EnableChA(enable);
        case RP_CH_2:
            return osc_axi_EnableChB(enable);
        case RP_CH_3:
            return osc_axi_EnableChC(enable);
        case RP_CH_4:
            return osc_axi_EnableChD(enable);
        default:
            return RP_EIPV;
    }
}

static const uint16_t* getAxiRawBuffer(rp_channel_t channel) {
    switch (channel) {
        case RP_CH_1:
        case RP_CH_2:
        case RP_CH_3:
        case RP_CH_4:
            return osc_axi_GetDataBufferCh(channel);
        default:
            ERROR_LOG("Channel is larger than allowed");
            return NULL;
    }
}

int acq_axi_GetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) {
    CHECK_CHANNEL

    auto raw_buffer = getAxiRawBuffer(channel);
    uint32_t buffer_size = 0;
    switch (channel) {
        case RP_CH_1:
            buffer_size = axi_ch_buffer_size_in_samples[0];
            break;
        case RP_CH_2:
            buffer_size = axi_ch_buffer_size_in_samples[1];
            break;
        case RP_CH_3:
            buffer_size = axi_ch_buffer_size_in_samples[2];
            break;
        case RP_CH_4:
            buffer_size = axi_ch_buffer_size_in_samples[3];
            break;
        default:
            return RP_EIPV;
    }

    if (!raw_buffer) {
        return RP_EOOR;
    }

    // rp_pinState_t mode;

    // if (acq_GetGain(channel, &mode) != RP_OK) {
    //     return RP_EOOR;
    // }

    bool is16BitEnable = false;
    acq_Get16BitMode(&is16BitEnable);

    uint8_t bits = 0;
    bool is_sign = false;
    int ret = rp_HPGetFastADCBits(&bits);
    ret |= rp_HPGetFastADCIsSigned(&is_sign);

    if (ret != RP_HW_CALIB_OK) {
        ERROR_LOG("Get calibaration: %d", ret);
        return RP_EOOR;
    }

    bits = is16BitEnable ? 16 : bits;

    uint32_t mask = ((uint64_t)1 << bits) - 1;

    for (uint32_t i = 0; i < (*size); ++i) {
        uint32_t cnts = (raw_buffer[(pos + i) % buffer_size]) & mask;
        if (is_sign)
            buffer[i] = cmn_CalibCntsSigned(cnts, bits, 1, 1, 0);
        else
            buffer[i] = cmn_CalibCntsUnsigned(cnts, bits, 1, 1, 0);
    }

    return RP_OK;
}

int acq_axi_GetDataRawDirect(rp_channel_t channel, uint32_t pos, uint32_t size, std::vector<std::span<int16_t>>* data) {

    CHECK_CHANNEL

    auto raw_buffer = getAxiRawBuffer(channel);
    uint32_t buffer_size = 0;
    switch (channel) {
        case RP_CH_1:
            buffer_size = axi_ch_buffer_size_in_samples[0];
            break;
        case RP_CH_2:
            buffer_size = axi_ch_buffer_size_in_samples[1];
            break;
        case RP_CH_3:
            buffer_size = axi_ch_buffer_size_in_samples[2];
            break;
        case RP_CH_4:
            buffer_size = axi_ch_buffer_size_in_samples[3];
            break;
        default:
            return RP_EIPV;
    }

    if (!raw_buffer) {
        return RP_EOOR;
    }

    if (data == NULL) {
        return RP_EOOR;
    }

    data->clear();
    for (uint32_t i = 0; i < size;) {
        auto index = (pos + i) % buffer_size;
        auto size_sub_buff = buffer_size - index;
        size_sub_buff = std::min(size_sub_buff, size - i);
        data->push_back({(int16_t*)&raw_buffer[index], (size_t)size_sub_buff});
        i += size_sub_buff;
    }

    return RP_OK;
}

int acq_axi_GetDataVEx(rp_channel_t channel, uint32_t pos, uint32_t* size, void* in_buffer, bool is_float) {

    CHECK_CHANNEL

    const volatile uint16_t* raw_buffer = getAxiRawBuffer(channel);
    uint32_t buffer_size = 0;
    switch (channel) {
        case RP_CH_1:
            buffer_size = axi_ch_buffer_size_in_samples[0];
            break;
        case RP_CH_2:
            buffer_size = axi_ch_buffer_size_in_samples[1];
            break;
        case RP_CH_3:
            buffer_size = axi_ch_buffer_size_in_samples[2];
            break;
        case RP_CH_4:
            buffer_size = axi_ch_buffer_size_in_samples[3];
            break;
        default:
            return RP_EIPV;
    }

    float fullScale;
    float gainValue;
    float offset;
    rp_pinState_t mode;

    if (acq_axi_GetOffset(channel, &offset) != RP_OK) {
        return RP_EOOR;
    }

    if (acq_GetGainV(channel, &gainValue) != RP_OK) {
        return RP_EOOR;
    }

    if (rp_HPGetHWADCFullScale(&fullScale) != RP_OK) {
        return RP_EOOR;
    }

    if (acq_GetGain(channel, &mode) != RP_OK) {
        return RP_EOOR;
    }

    rp_acq_ac_dc_mode_t power_mode;
    if (acq_GetAC_DC(channel, &power_mode) != RP_OK) {
        return RP_EOOR;
    }

    if (!raw_buffer) {
        return RP_EOOR;
    }

    bool is16BitEnable = false;
    acq_Get16BitMode(&is16BitEnable);
    uint32_t bitOffset = is16BitEnable ? cmn_CalculateBitShiftFor16BitMode() : 0;

    uint8_t bits = 0;
    uint_gain_calib_t calib;
    bool is_sign = true;

    int ret = rp_HPGetFastADCBits(&bits);
    ret |= rp_HPGetFastADCIsSigned(&is_sign);

    if (is_calib_fpga_ch[channel] == false) {
        switch (mode) {
            case RP_LOW:
                ret |= rp_CalibGetFastADCCalibValueI(convertCh(channel), convertPower(power_mode), &calib);
                break;

            case RP_HIGH:
                ret |= rp_CalibGetFastADCCalibValue_1_20I(convertCh(channel), convertPower(power_mode), &calib);
                break;

            default:
                ERROR_LOG("Unknown mode: %d", mode);
                return RP_EOOR;
                break;
        }
        calib.offset = calib.offset << bitOffset;
    } else {
        calib.base = 1;
        calib.gain = 1;
        calib.offset = 0;
    }

    if (ret != RP_HW_CALIB_OK) {
        ERROR_LOG("Get calibaration: %d", ret);
        return RP_EOOR;
    }

    float* buffer_f = is_float ? (float*)in_buffer : NULL;
    double* buffer_d = !is_float ? (double*)in_buffer : NULL;
    uint32_t cnts;

    bits = is16BitEnable ? 16 : bits;

    uint32_t mask = ((uint64_t)1 << bits) - 1;

    for (uint32_t i = 0; i < (*size); ++i) {
        cnts = raw_buffer[(pos + i) % buffer_size] & mask;
        float value = cmn_convertToVoltSigned(cnts, bits, fullScale, calib.gain, calib.base, calib.offset) * gainValue + offset;
        if (buffer_f)
            buffer_f[i] = value;
        if (buffer_d)
            buffer_d[i] = value;
    }

    return RP_OK;
}

int acq_axi_GetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) {
    return acq_axi_GetDataVEx(channel, pos, size, buffer, true);
}

// No buffer (the state after a reset): start and end at the start of the region.
static void acq_axi_ClearBuffer(rp_channel_t channel, uint32_t start) {
    if (start < 8) {
        return;  // no reserved region
    }
    switch (channel) {
        case RP_CH_1:
            osc_axi_SetAddressStartChA(start);
            osc_axi_SetAddressEndChA(start);
            break;
        case RP_CH_2:
            osc_axi_SetAddressStartChB(start);
            osc_axi_SetAddressEndChB(start);
            break;
        case RP_CH_3:
            osc_axi_SetAddressStartChC(start);
            osc_axi_SetAddressEndChC(start);
            break;
        case RP_CH_4:
            osc_axi_SetAddressStartChD(start);
            osc_axi_SetAddressEndChD(start);
            break;
        default:
            return;
    }
    axi_ch_buffer_size_in_samples[channel] = 0;
}

int acq_axi_SetBufferSamples(rp_channel_t channel, uint32_t address, uint32_t _samples) {

    CHECK_CHANNEL

    if (_samples == 0) {
        ERROR_LOG("The buffer must hold at least 8 samples");
        return RP_EOOR;
    }

    uint32_t start, res_size;
    axi_getOSReservedRegion(&start, &res_size);

    if (address < 8) {
        ERROR_LOG("The address must be greater than 8 bytes. Address: 0x%X", address);
        return RP_EOOR;
    }

    if (address < start) {
        ERROR_LOG("Start address lower than reserved. Address: 0x%X reserved 0x%X", address, start);
        return RP_EOOR;
    }

    if ((uint64_t)address + ((uint64_t)_samples - 4) * 2 > (uint64_t)start + res_size) {
        ERROR_LOG("The specified buffer size is greater than the reserved memory - 8 bytes. End address: 0x%X End reserved 0x%X", address + _samples * 2, start + res_size);
        return RP_EOOR;
    }

    if (_samples % 8) {
        ERROR_LOG("Buffer samples must be a multiple of 8");
        return RP_EOOR;
    }

    if (channel == RP_CH_1) {
        osc_axi_SetAddressStartChA(address);
        osc_axi_SetAddressEndChA(address + _samples * 2);
        axi_ch_buffer_size_in_samples[0] = _samples;
    }

    if (channel == RP_CH_2) {
        osc_axi_SetAddressStartChB(address);
        osc_axi_SetAddressEndChB(address + _samples * 2);
        axi_ch_buffer_size_in_samples[1] = _samples;
    }

    if (channel == RP_CH_3) {
        osc_axi_SetAddressStartChC(address);
        osc_axi_SetAddressEndChC(address + _samples * 2);
        axi_ch_buffer_size_in_samples[2] = _samples;
    }

    if (channel == RP_CH_4) {
        osc_axi_SetAddressStartChD(address);
        osc_axi_SetAddressEndChD(address + _samples * 2);
        axi_ch_buffer_size_in_samples[3] = _samples;
    }

    return RP_OK;
}

int acq_axi_SetBufferBytes(rp_channel_t channel, uint32_t address, uint32_t _size) {
    if (_size % 16) {
        ERROR_LOG("Buffer size must be a multiple of 16");
        return RP_EOOR;
    }
    return acq_axi_SetBufferSamples(channel, address, _size / 2);
}

int acq_axi_GetEnable(rp_channel_t channel, bool* enable) {

    CHECK_CHANNEL

    return osc_axi_GetEnableCh(channel, enable);
}

int acq_axi_GetBufferAddress(rp_channel_t channel, uint32_t* start, uint32_t* end) {

    CHECK_CHANNEL

    switch (channel) {
        case RP_CH_1:
            ECHECK(osc_axi_GetAddressStartChA(start))
            return osc_axi_GetAddressEndChA(end);
        case RP_CH_2:
            ECHECK(osc_axi_GetAddressStartChB(start))
            return osc_axi_GetAddressEndChB(end);
        case RP_CH_3:
            ECHECK(osc_axi_GetAddressStartChC(start))
            return osc_axi_GetAddressEndChC(end);
        case RP_CH_4:
            ECHECK(osc_axi_GetAddressStartChD(start))
            return osc_axi_GetAddressEndChD(end);
        default:
            return RP_EIPV;
    }
}

int acq_axi_GetMemoryRegion(uint32_t* _start, uint32_t* _size) {
    return axi_getOSReservedRegion(_start, _size);
}
