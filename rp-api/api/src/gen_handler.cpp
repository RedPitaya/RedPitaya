/**
* $Id: $
*
* @brief Red Pitaya library Generate handler interface
*
* @Author Red Pitaya
*
* (c) Red Pitaya  http://www.redpitaya.com
*/

#include "gen_handler.h"
#include <float.h>
#include <time.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "axi_manager.h"
#include "common.h"
#include "convert.hpp"
#include "generate.h"
#include "math.h"
#include "rp-i2c-max7311-c.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define CHECK_CHANNEL                                                                       \
    uint8_t channels_rp_HPGetFastDACChannelsCount = 0;                                      \
    if (rp_HPGetFastDACChannelsCount(&channels_rp_HPGetFastDACChannelsCount) != RP_HP_OK) { \
        ERROR_LOG("Can't get fast DAC channels count");                                     \
        return RP_NOTS;                                                                     \
    }                                                                                       \
    if (channel >= channels_rp_HPGetFastDACChannelsCount) {                                 \
        ERROR_LOG("Channel is larger than allowed");                                        \
        return RP_NOTS;                                                                     \
    }

/**
 * Channel configuration structure for signal generator
 * Contains all parameters needed to configure a signal generation channel
 */
typedef struct {
    // Basic signal parameters
    float amplitude = 1;              // Signal amplitude in volts
    float offset = 0;                 // DC offset in volts
    float dutyCycle = 0;              // Duty cycle for pulse waveforms (0-100%)
    float riseTime = 1;               // Rise time for trapezoidal waveforms in seconds
    float fallTime = 1;               // Fall time for trapezoidal waveforms in seconds
    float riseFallMin = 0.1;          // Minimum rise/fall time limit
    float riseFallMax = 1000;         // Maximum rise/fall time limit
    float frequency = 1000;           // Signal frequency in Hz
    float sweepStartFrequency = 100;  // Start frequency for sweep mode
    float sweepEndFrequency = 1000;   // End frequency for sweep mode
    float phase = 0;                  // Phase shift in degrees

    // Burst mode parameters
    int burstCount = 1;           // Number of cycles in burst mode
    int burstRepetition = 1;      // Number of burst repetitions
    uint32_t burstPeriod = 0;     // Period between bursts in microseconds
    float burstLastValue = 0;     // Last output value after burst
    float axiLastValue = 0;       // Last output value in axi buffer
    float initValue = 0;          // Initial output value
    float useLastSample = false;  // Flag to use last sample value

    // Waveform and mode parameters
    rp_waveform_t waveform = RP_WAVEFORM_SINE;                 // Waveform type (sine, square, triangle, etc.)
    rp_gen_sweep_mode_t sweepMode = RP_GEN_SWEEP_MODE_LINEAR;  // Sweep mode configuration
    rp_gen_sweep_dir_t sweepDir = RP_GEN_SWEEP_DIR_NORMAL;     // Sweep direction (up/down)
    uint32_t size = DAC_BUFFER_SIZE;                           // Buffer size for generated signal
    uint32_t arb_size = DAC_BUFFER_SIZE;                       // Size for arbitrary waveform data
    rp_gen_mode_t mode = RP_GEN_MODE_CONTINUOUS;               // Generator mode (continuous, burst, etc.)
    rp_gen_load_mode_t load_mode = RP_GEN_HI_Z;                // Output load mode (Hi-Z, 50 Ohm, etc.)

    // Protection and gain settings
    bool enableTempProtection = false;  // Enable temperature protection
    bool latchTempAlarm = false;        // Latch temperature alarm state
    rp_gen_gain_t gain = RP_GAIN_1X;    // Output gain setting (1x, 5x, etc.)

    // Arbitrary waveform data
    float arbitraryData[DAC_BUFFER_SIZE];  // Buffer for custom waveform samples

    // AXI memory management
    uint64_t axi_mem_reserved_index = 0;      // Reserved memory index in AXI space
    uint32_t axi_reserved_samples_count = 0;  // Number of reserved samples in AXI memory

    uint32_t waveform_sample_size = DAC_BUFFER_SIZE;

    std::vector<float> genData;  // The signal sent to the FPGA is saved in this variable.

} channel_config_t;

/**
 * Global channel configuration array
 * Contains configuration for two independent channels (channel 0 and channel 1)
 * Initialized with default safe values
 */
static channel_config_t g_channels[2];

int gen_SetDefaultValues() {

    uint8_t channels = 0;
    if (rp_HPGetFastDACChannelsCount(&channels) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC channels count");
        return RP_NOTS;
    }

    bool x5_gain = false;
    if (rp_HPGetIsGainDACx5(&x5_gain) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC gain mode");
        return RP_NOTS;
    }

    bool isAxi = false;
    if (rp_HPGetIsDMAinv0_94(&isAxi) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC AXI mode");
        return RP_NOTS;
    }

    for (int ch_i = 0; ch_i < channels; ch_i++) {
        rp_channel_t ch = convertChFromIndex(ch_i);
        gen_axi_SetEnable(ch, false);
        gen_Disable(ch);
        gen_setFrequency(ch, 1000);
        gen_setRiseFallMin(ch, 0.1);
        gen_setRiseFallMax(ch, 1000);
        gen_setRiseTime(ch, 1);
        gen_setFallTime(ch, 1);
        gen_setSweepStartFrequency(ch, 1000);
        gen_setSweepEndFrequency(ch, 1000);
        gen_setBurstRepetitions(ch, 1);
        gen_setWaveform(ch, RP_WAVEFORM_SINE);
        gen_setSweepMode(ch, RP_GEN_SWEEP_MODE_LINEAR);
        gen_setSweepDir(ch, RP_GEN_SWEEP_DIR_NORMAL);
        gen_setLoadMode(ch, RP_GEN_HI_Z);
        // amplitude 0 first: the offset is checked against the amplitude librp has, and another
        // process may have left a large one (the reset would then keep the old offset)
        gen_setAmplitude(ch, 0);
        gen_setOffset(ch, 0);

        float fs = 0;
        if (rp_HPGetFastDACOutFullScale(convertCh(ch), &fs) != RP_HP_OK) {
            ERROR_LOG("Can't get fast DAC out full scale");
            return RP_NOTS;
        }

        gen_setAmplitude(ch, fs * 0.8);
        gen_setDutyCycle(ch, 0.5);
        gen_setBurstCount(ch, 1);
        gen_setBurstPeriod(ch, 1000);  // Set 1 uS
        gen_setBurstLastValue(ch, 0);
        gen_setTriggerSource(ch, RP_GEN_TRIG_SRC_INTERNAL);
        gen_setPhase(ch, 0.0);
        gen_setGenMode(ch, RP_GEN_MODE_CONTINUOUS);
        gen_setInitGenValue(ch, 0);
        gen_setUseLastSample(ch, false);

        if (x5_gain)
            gen_setGainOut(ch, RP_GAIN_1X);
        if (isAxi)
            gen_axi_SetDecimation(ch, 1);
    }

    generate_ResetSM();
    return RP_OK;
}

int gen_GetDACSamplePeriod(double* value) {
    *value = 0;
    uint32_t speed = 0;
    int ret = rp_HPGetBaseFastDACSpeedHz(&speed);
    if (ret == RP_HP_OK) {
        *value = (double)1e9 / speed;
    }
    return ret;
}

int gen_Disable(rp_channel_t channel) {

    CHECK_CHANNEL

    return generate_setOutputDisable(channel, true);
}

int gen_Enable(rp_channel_t channel) {

    CHECK_CHANNEL

    return generate_setOutputDisable(channel, false);
}

int gen_EnableSync(bool enable) {
    return generate_setOutputEnableSync(enable);
}

int gen_IsEnable(rp_channel_t channel, bool* value) {

    CHECK_CHANNEL

    return generate_getOutputEnabled(channel, value);
}

int gen_checkAmplitudeAndOffset(rp_channel_t channel, float amplitude, float offset) {
    float fs = 0;
    if (rp_HPGetFastDACOutFullScale(convertCh(channel), &fs) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC out full scale");
        return RP_NOTS;
    }

    if ((int)((fabs(amplitude) + fabs(offset)) * 100000) > (int)(fs * 100000)) {
        return RP_EOOR;
    }
    return RP_OK;
}

int gen_setAmplitudeAndOffsetOrigin(rp_channel_t channel) {

    CHECK_CHANNEL

    return generate_setAmplitudeAndOffsetOrigin(channel, g_channels[channel].gain);
}

int gen_setAmplitudeCheck(rp_channel_t channel, float amplitude) {

    CHECK_CHANNEL

    float koff = g_channels[channel].load_mode == RP_GEN_50Ohm ? 2.0 : 1.0;

    if (gen_checkAmplitudeAndOffset(channel, amplitude * koff, g_channels[channel].offset * koff) != RP_OK) {
        return RP_EOOR;
    }

    return RP_OK;
}

int gen_setAmplitude(rp_channel_t channel, float amplitude) {

    CHECK_CHANNEL

    float koff = g_channels[channel].load_mode == RP_GEN_50Ohm ? 2.0 : 1.0;

    int ret = gen_setAmplitudeCheck(channel, amplitude);
    if (ret != RP_OK)
        return ret;

    g_channels[channel].amplitude = amplitude;
    return generate_setAmplitude(channel, g_channels[channel].gain, amplitude * koff);
}

int gen_getAmplitude(rp_channel_t channel, float* amplitude) {

    CHECK_CHANNEL

    *amplitude = g_channels[channel].amplitude;

    return RP_OK;
}

int gen_setOffsetCheck(rp_channel_t channel, float offset) {

    CHECK_CHANNEL

    float koff = g_channels[channel].load_mode == RP_GEN_50Ohm ? 2.0 : 1.0;

    if (gen_checkAmplitudeAndOffset(channel, g_channels[channel].amplitude * koff, offset * koff) != RP_OK) {
        return RP_EOOR;
    }

    return RP_OK;
}

int gen_setOffset(rp_channel_t channel, float offset) {

    CHECK_CHANNEL

    float koff = g_channels[channel].load_mode == RP_GEN_50Ohm ? 2.0 : 1.0;

    int ret = gen_setOffsetCheck(channel, offset);
    if (ret != RP_OK)
        return ret;

    g_channels[channel].offset = offset;

    return generate_setDCOffset(channel, g_channels[channel].gain, offset * koff);
}

int gen_getOffset(rp_channel_t channel, float* offset) {

    CHECK_CHANNEL

    *offset = g_channels[channel].offset;

    return RP_OK;
}

int gen_setRiseFallMin(rp_channel_t channel, float min) {

    CHECK_CHANNEL

    g_channels[channel].riseFallMin = min;
    if (g_channels[channel].riseTime < g_channels[channel].riseFallMin) {
        g_channels[channel].riseTime = g_channels[channel].riseFallMin;
    }
    if (g_channels[channel].fallTime < g_channels[channel].riseFallMin) {
        g_channels[channel].fallTime = g_channels[channel].riseFallMin;
    }
    return RP_OK;
}

int gen_getRiseFallMin(rp_channel_t channel, float* min) {

    CHECK_CHANNEL

    *min = g_channels[channel].riseFallMin;
    return RP_OK;
}

int gen_setRiseFallMax(rp_channel_t channel, float max) {

    CHECK_CHANNEL

    g_channels[channel].riseFallMax = max;
    if (g_channels[channel].riseTime > g_channels[channel].riseFallMax) {
        g_channels[channel].riseTime = g_channels[channel].riseFallMax;
    }
    if (g_channels[channel].fallTime > g_channels[channel].riseFallMax) {
        g_channels[channel].fallTime = g_channels[channel].riseFallMax;
    }

    return RP_OK;
}

int gen_getRiseFallMax(rp_channel_t channel, float* max) {

    CHECK_CHANNEL

    *max = g_channels[channel].riseFallMax;
    return RP_OK;
}

int gen_setFrequency(rp_channel_t channel, float frequency) {

    CHECK_CHANNEL

    uint32_t base_freq = 0;
    if (rp_HPGetBaseFastDACSpeedHz(&base_freq) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC base rate");
        return RP_NOTS;
    }

    // above 0 (0 gave inf rise and fall times and undefined behaviour in the synthesis) and not NaN
    if (!(frequency > 0) || frequency > base_freq / 2) {
        return RP_EOOR;
    }

    g_channels[channel].frequency = frequency;
    gen_setBurstPeriodTicks(channel, g_channels[channel].burstPeriod);
    gen_setRiseFallMin(channel, 1000000.0 / frequency * RISE_FALL_MIN_RATIO);
    gen_setRiseFallMax(channel, 1000000.0 / frequency * RISE_FALL_MAX_RATIO);

    generate_setFrequency(channel, frequency, base_freq, g_channels[channel].waveform_sample_size);
    return synthesize_signal(channel);
}

int gen_setFrequencyDirect(rp_channel_t channel, float frequency) {

    CHECK_CHANNEL

    uint32_t base_freq = 0;
    if (rp_HPGetBaseFastDACSpeedHz(&base_freq) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC base rate");
        return RP_NOTS;
    }

    if (!(frequency > 0) || frequency > base_freq / 2) {
        return RP_EOOR;
    }

    g_channels[channel].frequency = frequency;

    gen_setRiseFallMin(channel, 1000000.0 / frequency * RISE_FALL_MIN_RATIO);
    gen_setRiseFallMax(channel, 1000000.0 / frequency * RISE_FALL_MAX_RATIO);

    return generate_setFrequency(channel, frequency, base_freq, g_channels[channel].waveform_sample_size);
}

int gen_getFrequency(rp_channel_t channel, float* frequency) {

    CHECK_CHANNEL

    *frequency = g_channels[channel].frequency;
    return RP_OK;
}

int gen_setSweepStartFrequency(rp_channel_t channel, float frequency) {

    CHECK_CHANNEL

    uint32_t base_freq = 0;
    if (rp_HPGetBaseFastDACSpeedHz(&base_freq) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC base rate");
        return RP_NOTS;
    }

    if (frequency < 0 || frequency > base_freq / 2) {
        return RP_EOOR;
    }
    g_channels[channel].sweepStartFrequency = frequency;
    return synthesize_signal(channel);
}

int gen_getSweepStartFrequency(rp_channel_t channel, float* frequency) {

    CHECK_CHANNEL

    *frequency = g_channels[channel].sweepStartFrequency;
    return RP_OK;
}

int gen_setSweepEndFrequency(rp_channel_t channel, float frequency) {

    CHECK_CHANNEL

    uint32_t base_freq = 0;
    if (rp_HPGetBaseFastDACSpeedHz(&base_freq) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC base rate");
        return RP_NOTS;
    }

    if (frequency < 0 || frequency > base_freq / 2) {
        return RP_EOOR;
    }

    g_channels[channel].sweepEndFrequency = frequency;
    return synthesize_signal(channel);
}

int gen_getSweepEndFrequency(rp_channel_t channel, float* frequency) {

    CHECK_CHANNEL

    *frequency = g_channels[channel].sweepEndFrequency;
    return RP_OK;
}

int gen_setPhase(rp_channel_t channel, float phase) {

    CHECK_CHANNEL

    if (phase < PHASE_MIN || phase > PHASE_MAX) {
        return RP_EOOR;
    }
    g_channels[channel].phase = phase;
    return synthesize_signal(channel);
}

int gen_getPhase(rp_channel_t channel, float* phase) {

    CHECK_CHANNEL

    *phase = g_channels[channel].phase;
    return RP_OK;
}

int gen_setWaveform(rp_channel_t channel, rp_waveform_t type) {

    CHECK_CHANNEL

    g_channels[channel].waveform = type;
    if (type == RP_WAVEFORM_ARBITRARY) {
        g_channels[channel].size = g_channels[channel].arb_size;
    } else {
        g_channels[channel].size = DAC_BUFFER_SIZE;
    }
    if (type != RP_WAVEFORM_NOISE) {
        generate_setEnableRandom(channel, false);
        return synthesize_signal(channel);
    } else {
        clock_t start = clock();
        generate_setRandomSeed(channel, (uint32_t)start);
        generate_setEnableRandom(channel, true);
        return RP_OK;
    }
}

int gen_getWaveform(rp_channel_t channel, rp_waveform_t* type) {

    CHECK_CHANNEL

    *type = g_channels[channel].waveform;
    return RP_OK;
}

int gen_setSweepMode(rp_channel_t channel, rp_gen_sweep_mode_t mode) {

    CHECK_CHANNEL

    g_channels[channel].sweepMode = mode;

    return synthesize_signal(channel);
}

int gen_getSweepMode(rp_channel_t channel, rp_gen_sweep_mode_t* mode) {

    CHECK_CHANNEL

    *mode = g_channels[channel].sweepMode;
    return RP_OK;
}

int gen_setSweepDir(rp_channel_t channel, rp_gen_sweep_dir_t mode) {
    CHECK_CHANNEL

    g_channels[channel].sweepDir = mode;
    return synthesize_signal(channel);
}

int gen_getSweepDir(rp_channel_t channel, rp_gen_sweep_dir_t* mode) {

    CHECK_CHANNEL

    *mode = g_channels[channel].sweepDir;
    return RP_OK;
}

int gen_setArbWaveform(rp_channel_t channel, float* data, uint32_t length) {

    CHECK_CHANNEL

    // the buffer of the channel holds DAC_BUFFER_SIZE samples
    if (data == NULL || length == 0 || length > DAC_BUFFER_SIZE) {
        ERROR_LOG("The arbitrary waveform must have 1..%d samples, not %u", DAC_BUFFER_SIZE, length);
        return RP_EOOR;
    }

    float fs = 1;

    bool is_sign = false;
    if (rp_HPGetFastDACIsSigned(&is_sign) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC sign value");
        return RP_NOTS;
    }

    // Save data
    float* pointer = g_channels[channel].arbitraryData;

    for (uint32_t i = 0; i < length; i++) {
        pointer[i] = data[i] < -fs ? -fs : (data[i] > fs ? fs : data[i]);
    }

    for (uint32_t i = length; i < DAC_BUFFER_SIZE; i++) {  // clear the rest of the buffer
        pointer[i] = 0;
    }

    g_channels[channel].arb_size = length;
    if (g_channels[channel].waveform == RP_WAVEFORM_ARBITRARY) {
        return synthesize_signal(channel);
    }

    return RP_OK;
}

int gen_getArbWaveform(rp_channel_t channel, float* data, uint32_t* length) {

    CHECK_CHANNEL

    // If this data was not set, then this method will return incorrect data
    float* pointer = g_channels[channel].arbitraryData;
    // *length holds the room of the caller's buffer: no more is written
    if (*length < g_channels[channel].arb_size) {
        ERROR_LOG("The buffer holds %u samples, the arbitrary waveform has %u", *length, g_channels[channel].arb_size);
        return RP_EOOR;
    }
    *length = g_channels[channel].arb_size;

    for (uint32_t i = 0; i < *length; ++i) {
        data[i] = pointer[i];
    }
    return RP_OK;
}

int gen_setDutyCycle(rp_channel_t channel, float ratio) {

    CHECK_CHANNEL

    // a fraction 0..1 (the check allowed 0..100: 50 gave a constant +1), not NaN
    if (!(ratio >= DUTY_CYCLE_MIN && ratio <= DUTY_CYCLE_MAX)) {
        return RP_EOOR;
    }

    g_channels[channel].dutyCycle = ratio;
    return synthesize_signal(channel);
}

int gen_getDutyCycle(rp_channel_t channel, float* ratio) {

    CHECK_CHANNEL

    *ratio = g_channels[channel].dutyCycle;
    return RP_OK;
}

int gen_setRiseTime(rp_channel_t channel, float time) {

    CHECK_CHANNEL

    if (time < g_channels[channel].riseFallMin) {
        time = g_channels[channel].riseFallMin;
    }
    if (time > g_channels[channel].riseFallMax) {
        time = g_channels[channel].riseFallMax;
    }

    g_channels[channel].riseTime = time;
    return synthesize_signal(channel);
}

int gen_getRiseTime(rp_channel_t channel, float* time) {

    CHECK_CHANNEL

    *time = g_channels[channel].riseTime;
    return RP_OK;
}

int gen_setFallTime(rp_channel_t channel, float time) {

    CHECK_CHANNEL

    if (time < g_channels[channel].riseFallMin) {
        time = g_channels[channel].riseFallMin;
    }
    if (time > g_channels[channel].riseFallMax) {
        time = g_channels[channel].riseFallMax;
    }

    g_channels[channel].fallTime = time;
    return synthesize_signal(channel);
}

int gen_getFallTime(rp_channel_t channel, float* time) {

    CHECK_CHANNEL

    *time = g_channels[channel].fallTime;
    return RP_OK;
}

int gen_setGenMode(rp_channel_t channel, rp_gen_mode_t mode) {

    CHECK_CHANNEL

    g_channels[channel].mode = mode;

    if (mode == RP_GEN_MODE_CONTINUOUS) {
        generate_setGatedBurst(channel, 0);
        generate_setBurstDelay(channel, 0);
        generate_setBurstRepetitions(channel, 0);
        generate_setBurstCount(channel, 0);
        return RP_OK;
    } else if (mode == RP_GEN_MODE_BURST) {
        gen_setBurstCount(channel, g_channels[channel].burstCount);
        gen_setBurstRepetitions(channel, g_channels[channel].burstRepetition);
        gen_setBurstPeriodTicks(channel, g_channels[channel].burstPeriod);
        return RP_OK;
    } else if (mode == RP_GEN_MODE_STREAM) {
        return RP_EUF;
    } else {
        return RP_EIPV;
    }
}

int gen_getGenMode(rp_channel_t channel, rp_gen_mode_t* mode) {

    CHECK_CHANNEL

    *mode = g_channels[channel].mode;
    return RP_OK;
}

int gen_setBurstCount(rp_channel_t channel, int num) {

    CHECK_CHANNEL

    rp_gen_mode_t mode = g_channels[channel].mode;

    if (num < BURST_COUNT_MIN || num > BURST_COUNT_MAX) {
        return RP_EOOR;
    }

    g_channels[channel].burstCount = num;
    gen_setBurstPeriodTicks(channel, g_channels[channel].burstPeriod);
    if (mode == RP_GEN_MODE_BURST) {
        int ret = generate_setBurstCount(channel, (uint32_t)num);
        return ret;
    }
    return RP_OK;
}

int gen_getBurstCount(rp_channel_t channel, int* num) {

    CHECK_CHANNEL

    *num = g_channels[channel].burstCount;
    return RP_OK;
}

int gen_setUseLastSample(rp_channel_t channel, bool enable) {

    CHECK_CHANNEL

    g_channels[channel].useLastSample = enable;

    return gen_setBurstLastValue(channel, g_channels[channel].burstLastValue);
}

int gen_getUseLastSample(rp_channel_t channel, bool* enable) {

    CHECK_CHANNEL

    *enable = g_channels[channel].useLastSample;

    return RP_OK;
}

int gen_setBurstLastValue(rp_channel_t channel, float amplitude) {

    CHECK_CHANNEL

    float koff = g_channels[channel].load_mode == RP_GEN_50Ohm ? 2.0 : 1.0;

    float a = amplitude;

    if (g_channels[channel].useLastSample) {
        bool axiEnable = false;
        gen_axi_GetEnable(channel, &axiEnable);
        if (axiEnable) {
            a = g_channels[channel].amplitude * g_channels[channel].axiLastValue;
        } else {
            const std::vector<float>* data = nullptr;
            gen_getWaveformDataV(channel, &data);
            // the last sample the channel plays: the waveform is waveform_sample_size samples (an
            // arbitrary one may be shorter than the buffer, the rest is 0). No waveform yet (a new
            // process without a reset): the given value, the hold applies when one is synthesized.
            const size_t played = std::min<size_t>(g_channels[channel].waveform_sample_size, data->size());
            if (played > 0) {
                a = g_channels[channel].amplitude * data->at(played - 1);
            }
        }
    }

    int ret = generate_setBurstLastValue(channel, g_channels[channel].gain, a * koff);
    if (ret == RP_OK) {
        g_channels[channel].burstLastValue = amplitude;
    }
    return ret;
}

int gen_getBurstLastValue(rp_channel_t channel, float* amplitude) {

    CHECK_CHANNEL

    *amplitude = g_channels[channel].burstLastValue;
    return RP_OK;
}

int gen_setInitGenValue(rp_channel_t channel, float amplitude) {

    CHECK_CHANNEL

    float koff = g_channels[channel].load_mode == RP_GEN_50Ohm ? 2.0 : 1.0;

    int ret = generate_setInitGenValue(channel, g_channels[channel].gain, amplitude * koff);
    if (ret == RP_OK) {
        g_channels[channel].initValue = amplitude;
    }
    return ret;
}

int gen_getInitGenValue(rp_channel_t channel, float* amplitude) {

    CHECK_CHANNEL

    *amplitude = g_channels[channel].initValue;
    return RP_OK;
}

int gen_setBurstRepetitions(rp_channel_t channel, int repetitions) {

    CHECK_CHANNEL

    rp_gen_mode_t mode = g_channels[channel].mode;

    if (repetitions < BURST_REPETITIONS_MIN || repetitions > BURST_REPETITIONS_MAX) {
        return RP_EOOR;
    }

    g_channels[channel].burstRepetition = repetitions;
    if (mode == RP_GEN_MODE_BURST) {
        int ret = generate_setBurstRepetitions(channel, (uint32_t)(repetitions - 1));
        return ret;
    }
    return RP_OK;
}

int gen_getBurstRepetitions(rp_channel_t channel, int* repetitions) {

    CHECK_CHANNEL

    *repetitions = g_channels[channel].burstRepetition;
    return RP_OK;
}

int gen_setBurstPeriod(rp_channel_t channel, float period) {

    CHECK_CHANNEL

    static float adc_rate = rp_HPGetBaseFastDACSpeedHzOrDefault();
    static double tick_time_raw = 1000000000.0 / adc_rate;
    static double tick_time = round(tick_time_raw * 1000.0) / 1000.0;

    // Max 4 second; above 0 (a negative one was undefined behaviour), not NaN
    if (!(period > 0) || period * 1000.f > NANO * 4.0f) {
        return RP_EOOR;
    }

    // TRACE("freq %f sigLen %d burstCount %d period %d delay %d", freq, sigLen, burstCount, period, delay)

    uint32_t periodi32 = period * 1000.0f / tick_time + 0.5;
    return gen_setBurstPeriodTicks(channel, periodi32);
}

int gen_getBurstPeriod(rp_channel_t channel, float* period) {

    CHECK_CHANNEL

    static double adc_rate = rp_HPGetBaseFastDACSpeedHzOrDefault();
    static double tick_time = 1.0e9 / adc_rate;

    uint32_t ticks = 0;
    auto ret = gen_getBurstPeriodTicks(channel, &ticks);

    double period_ns = (double)ticks * tick_time;
    double period_us = round(period_ns * 1000.0) / 1000000.0;
    *period = (float)period_us;

    return ret;
}

int gen_setBurstPeriodD(rp_channel_t channel, double period) {

    CHECK_CHANNEL

    static float adc_rate = rp_HPGetBaseFastDACSpeedHzOrDefault();
    static double tick_time_raw = 1000000000.0 / adc_rate;
    static double tick_time = round(tick_time_raw * 1000.0) / 1000.0;

    // Max 4 second; above 0, not NaN
    if (!(period > 0) || period * 1000.0 > NANO * 4.0) {
        return RP_EOOR;
    }

    // TRACE("freq %f sigLen %d burstCount %d period %d delay %d", freq, sigLen, burstCount, period, delay)
    uint32_t periodi32 = period * 1000.0 / tick_time + 0.5;
    return gen_setBurstPeriodTicks(channel, periodi32);
}

int gen_getBurstPeriodD(rp_channel_t channel, double* period) {
    CHECK_CHANNEL

    static double adc_rate = rp_HPGetBaseFastDACSpeedHzOrDefault();
    static double tick_time = 1.0e9 / adc_rate;

    uint32_t ticks = 0;
    auto ret = gen_getBurstPeriodTicks(channel, &ticks);

    double period_ns = (double)ticks * tick_time;
    double period_us = round(period_ns * 1000.0) / 1000000.0;
    *period = period_us;

    return ret;
}

int gen_setBurstPeriodTicks(rp_channel_t channel, uint32_t ticks) {

    CHECK_CHANNEL

    g_channels[channel].burstPeriod = ticks;

    rp_gen_mode_t mode = g_channels[channel].mode;

    if (mode == RP_GEN_MODE_BURST) {
        uint32_t periodi32 = (uint32_t)round(ticks);
        int ret = generate_setBurstDelay(channel, periodi32);
        return ret;
    }
    return RP_OK;
}

int gen_getBurstPeriodTicks(rp_channel_t channel, uint32_t* ticks) {
    CHECK_CHANNEL

    *ticks = g_channels[channel].burstPeriod;
    return RP_OK;
}

int gen_setTriggerSource(rp_channel_t channel, rp_trig_src_t src) {

    CHECK_CHANNEL

    // if (src == RP_GEN_TRIG_GATED_BURST) {
    //     generate_setGatedBurst(channel, 1);
    //     return generate_setGatedBurst(channel, 2);
    // }
    // else {
    //     generate_setGatedBurst(channel, 0);
    // }

    if (src == RP_GEN_TRIG_SRC_INTERNAL) {
        return generate_setTriggerSource(channel, 1);
    } else if (src == RP_GEN_TRIG_SRC_EXT_PE) {
        return generate_setTriggerSource(channel, 2);
    } else if (src == RP_GEN_TRIG_SRC_EXT_NE) {
        return generate_setTriggerSource(channel, 3);
    } else {
        return RP_EIPV;
    }
}

int gen_getTriggerSource(rp_channel_t channel, rp_trig_src_t* src) {

    CHECK_CHANNEL

    uint32_t val = 0;
    int ret = generate_getTriggerSource(channel, &val);
    *src = (rp_trig_src_t)val;
    return ret;
}

int gen_Trigger(uint32_t channel) {

    switch (channel) {
        case RP_CH_1:
        case RP_CH_2:
            gen_ResetChannelSM((rp_channel_t)channel);
            return generate_Trigger((rp_channel_t)channel);

        default:
            return RP_EOOR;
    }
}

int gen_TriggerOnly(uint32_t channel) {

    switch (channel) {
        case RP_CH_1:
        case RP_CH_2:
            return generate_Trigger((rp_channel_t)channel);

        default:
            return RP_EOOR;
    }
}

int gen_TriggerOnlyBoth() {
    return generate_TriggerBoth();
}

int gen_TriggerSync() {
    generate_ResetSM();
    return generate_simultaneousTrigger();
}

int gen_ResetChannelSM(rp_channel_t channel) {
    return generate_ResetChannelSM(channel);
}

int gen_SynchroniseSM() {
    return generate_ResetSM();
}

int gen_getWaveformDataV(rp_channel_t channel, const std::vector<float>** data) {

    CHECK_CHANNEL

    *data = &g_channels[channel].genData;
    return RP_OK;
}

int synthesize_signal(rp_channel_t channel) {

    CHECK_CHANNEL

    g_channels[channel].genData.resize(DAC_BUFFER_SIZE);
    float data[DAC_BUFFER_SIZE];

    uint32_t base_freq = 0;
    if (rp_HPGetBaseFastDACSpeedHz(&base_freq) != RP_HP_OK) {
        ERROR_LOG("Can't get fast ADC base rate");
        return RP_NOTS;
    }

    rp_waveform_t waveform = g_channels[channel].waveform;
    float dutyCycle = g_channels[channel].dutyCycle;
    float frequency = g_channels[channel].frequency;
    float riseTime = g_channels[channel].riseTime;
    float fallTime = g_channels[channel].fallTime;
    float sweepStartFreq = g_channels[channel].sweepStartFrequency;
    float sweepEndFreq = g_channels[channel].sweepEndFrequency;
    rp_gen_sweep_mode_t sweep_mode = g_channels[channel].sweepMode;
    rp_gen_sweep_dir_t sweep_dir = g_channels[channel].sweepDir;
    uint32_t size = g_channels[channel].size;
    int32_t phase = (g_channels[channel].phase * DAC_BUFFER_SIZE / 360.0);
    float phaseRad = g_channels[channel].phase / 180.0 * M_PI;

    uint16_t buf_size = DAC_BUFFER_SIZE;
    if (waveform == RP_WAVEFORM_SWEEP || waveform == RP_WAVEFORM_ARBITRARY)
        phase = 0;

    float scale = 1;

    switch (waveform) {
        case RP_WAVEFORM_SINE:
            synthesis_sin(scale, data, buf_size);
            break;
        case RP_WAVEFORM_TRIANGLE:
            synthesis_triangle(scale, data, buf_size);
            break;
        case RP_WAVEFORM_SQUARE:
            synthesis_square(scale, frequency, riseTime, fallTime, data, buf_size);
            break;
        case RP_WAVEFORM_RAMP_UP:
            synthesis_rampUp(scale, data, buf_size);
            break;
        case RP_WAVEFORM_RAMP_DOWN:
            synthesis_rampDown(scale, data, buf_size);
            break;
        case RP_WAVEFORM_DC:
            synthesis_DC(scale, data, buf_size);
            break;
        case RP_WAVEFORM_DC_NEG:
            synthesis_DC_NEG(scale, data, buf_size);
            break;
        case RP_WAVEFORM_PWM:
            synthesis_PWM(scale, dutyCycle, data, buf_size);
            break;
        case RP_WAVEFORM_ARBITRARY:
            synthesis_arbitrary(scale, channel, data, &size);
            break;
        case RP_WAVEFORM_SWEEP:
            synthesis_sweep(scale, frequency, sweepStartFreq, sweepEndFreq, phaseRad, sweep_mode, sweep_dir, data, buf_size);
            break;
        default:
            return RP_EIPV;
    }
    if (waveform != RP_WAVEFORM_ARBITRARY)
        size = buf_size;
    if (g_channels[channel].waveform_sample_size != size) {
        g_channels[channel].waveform_sample_size = size;
        TRACE_SHORT("Set new waveworm size %d", g_channels[channel].waveform_sample_size)
        generate_setFrequency(channel, frequency, base_freq, g_channels[channel].waveform_sample_size);
        gen_TriggerOnly(channel);
    }
    auto ret = generate_writeData(channel, data, phase, size, g_channels[channel].genData.data());
    if (ret == RP_OK && g_channels[channel].useLastSample) {
        gen_setBurstLastValue(channel, g_channels[channel].burstLastValue);
    }
    return ret;
}

int synthesis_sin(float scale, float* data_out, uint16_t buffSize) {
    for (int unsigned i = 0; i < DAC_BUFFER_SIZE; i++) {
        data_out[i] = (float)(sin(2 * M_PI * (float)i / (float)buffSize)) * scale;
    }
    return RP_OK;
}

int synthesis_triangle(float scale, float* data_out, uint16_t buffSize) {
    for (int unsigned i = 0; i < DAC_BUFFER_SIZE; i++) {
        data_out[i] = (float)((asin(sin(2 * M_PI * (float)i / (float)buffSize)) / M_PI * 2)) * scale;
    }
    return RP_OK;
}

int synthesis_rampUp(float scale, float* data_out, uint16_t buffSize) {
    data_out[DAC_BUFFER_SIZE - 1] = 0;
    for (int unsigned i = 0; i < DAC_BUFFER_SIZE - 1; i++) {
        data_out[DAC_BUFFER_SIZE - i - 2] = (float)(-1.0 * (acos(cos(M_PI * (float)i / (float)buffSize)) / M_PI - 1)) * scale;
    }
    return RP_OK;
}

int synthesis_rampDown(float scale, float* data_out, uint16_t buffSize) {
    data_out[DAC_BUFFER_SIZE - 1] = 0;
    for (int unsigned i = 0; i < DAC_BUFFER_SIZE - 1; i++) {
        data_out[i] = (float)(-1.0 * (acos(cos(M_PI * (float)i / (float)buffSize)) / M_PI - 1)) * scale;
    }
    return RP_OK;
}

int synthesis_DC(float scale, float* data_out, uint16_t buffSize) {
    for (int unsigned i = 0; i < buffSize; i++) {
        data_out[i] = 1.0 * scale;
    }
    return RP_OK;
}

int synthesis_DC_NEG(float scale, float* data_out, uint16_t buffSize) {
    for (int unsigned i = 0; i < buffSize; i++) {
        data_out[i] = -1.0 * scale;
    }
    return RP_OK;
}

int synthesis_PWM(float scale, float ratio, float* data_out, uint16_t buffSize) {
    // calculate number of samples that need to be high
    int h = (int)(buffSize * ratio);

    for (int i = 0; i < DAC_BUFFER_SIZE; i++) {
        if (i < h) {
            data_out[i] = 1.0;
        } else {
            data_out[i] = (float)-1.0;
        }
        data_out[i] *= scale;
    }
    return RP_OK;
}

int synthesis_arbitrary(float scale, rp_channel_t channel, float* data_out, uint32_t* size) {

    CHECK_CHANNEL

    float* pointer = g_channels[channel].arbitraryData;

    for (int unsigned i = 0; i < DAC_BUFFER_SIZE; i++) {
        data_out[i] = pointer[i] * scale;
    }
    *size = g_channels[channel].arb_size;
    return RP_OK;
}

int synthesis_square(float scale, float frequency, float riseTime, float fallTime, float* data_out, uint16_t buffSize) {

    float period_us = 1000000.0 / frequency;
    uint16_t riseTimeSamples = (uint16_t)(riseTime / period_us * buffSize);
    if (riseTimeSamples == 0)
        riseTimeSamples = 1;
    uint16_t fallTimeSamples = (uint16_t)(fallTime / period_us * buffSize);
    if (fallTimeSamples == 0)
        fallTimeSamples = 1;

    for (int unsigned i = 0; i < DAC_BUFFER_SIZE - 1; i++) {
        int x = (i % buffSize);
        if (x < riseTimeSamples / 2) {
            data_out[i] = (float)x / ((float)riseTimeSamples / 2.0f);
        } else if (x < (buffSize - fallTimeSamples) / 2) {
            data_out[i] = 1.0f;
        } else if (x < (buffSize + fallTimeSamples) / 2) {
            if (fallTimeSamples > 1) {
                data_out[i] = 1.0f - 2.0f * (float)(x - (buffSize - fallTimeSamples) / 2.0f) / ((float)fallTimeSamples);
                if (data_out[i] > 1) {
                    data_out[i] = 1;
                }
            } else {
                data_out[i] = 0;
            }
        } else if (x < buffSize - (riseTimeSamples / 2)) {
            data_out[i] = -1.0f;
        } else {
            data_out[i] = -1.0f + (float)(x - (buffSize - (riseTimeSamples / 2.0f))) / ((float)riseTimeSamples / 2.0f);
        }
        data_out[i] *= scale;
    }
    data_out[DAC_BUFFER_SIZE - 1] = 0;
    return RP_OK;
}

int synthesis_square_Z20_250(float scale, float frequency, float* data_out, uint16_t buffSize) {
    (void)(frequency);
    for (int unsigned i = 0; i < DAC_BUFFER_SIZE; i++) {
        if ((i % buffSize) < buffSize / 2.0)
            data_out[i] = 1.0f;
        else
            data_out[i] = -1.0f;
        data_out[i] *= scale;
    }

    return RP_OK;
}

int synthesis_sweep(float scale, float frequency, float frequency_start, float frequency_end, float phaseRad, rp_gen_sweep_mode_t mode, rp_gen_sweep_dir_t dir, float* data_out,
                    uint16_t buffSize) {
    if (frequency <= 0 || frequency_start <= 0 || frequency_end <= 0) {
        // the caller ignores the result: leave a defined (silent) buffer
        for (unsigned int i = 0; i < buffSize; i++)
            data_out[i] = 0;
        return RP_EOOR;
    }

    // The buffer holds one sweep and is played `frequency` times per second. The phase is the
    // integral of the instantaneous frequency f(u), u = 0..1 from start to end frequency:
    //   linear: f(u) = fs + (fe - fs) * u,  F(u) = fs * u + (fe - fs) * u^2 / 2
    //   log:    f(u) = fs * exp(k * u),     F(u) = fs * (exp(k * u) - 1) / k,  k = ln(fe / fs)
    const double fs = frequency_start;
    const double fe = frequency_end;
    const double k = log(fe / fs);
    auto integral = [&](double u) -> double {
        if (mode == RP_GEN_SWEEP_MODE_LOG && fabs(k) > 1e-12)
            return fs * (exp(k * u) - 1) / k;
        return fs * u + (fe - fs) * u * u / 2;
    };

    const double window = 1.0 / frequency;
    for (unsigned int i = 0; i < buffSize; i++) {
        const double x = (double)i / (double)buffSize;
        double cycles;
        if (dir == RP_GEN_SWEEP_DIR_UP_DOWN) {
            // half the window up (u = 2x), half down (u = 2 - 2x); the phase keeps running
            cycles = x <= 0.5 ? integral(2 * x) / 2 : integral(1) - integral(2 - 2 * x) / 2;
        } else {
            cycles = integral(x);
        }
        data_out[i] = sin(2 * M_PI * cycles * window + phaseRad) * scale;
    }
    return RP_OK;
}

int triggerIfInternal(rp_channel_t channel) {
    uint32_t value;
    generate_getTriggerSource(channel, &value);
    if (value == RP_GEN_TRIG_SRC_INTERNAL) {
        generate_setTriggerSource(channel, 1);
    }
    return RP_OK;
}

int gen_setEnableTempProtection(rp_channel_t channel, bool enable) {

    CHECK_CHANNEL

    if (!rp_HPGetFastDACIsTempProtectionOrDefault())
        return RP_NOTS;

    g_channels[channel].enableTempProtection = enable;
    return generate_setEnableTempProtection(channel, enable);
}

int gen_getEnableTempProtection(rp_channel_t channel, bool* enable) {

    CHECK_CHANNEL

    if (!rp_HPGetFastDACIsTempProtectionOrDefault())
        return RP_NOTS;

    return generate_getEnableTempProtection(channel, enable);
}

int gen_setLatchTempAlarm(rp_channel_t channel, bool status) {

    CHECK_CHANNEL

    if (!rp_HPGetFastDACIsTempProtectionOrDefault())
        return RP_NOTS;

    g_channels[channel].latchTempAlarm = status;
    return generate_setLatchTempAlarm(channel, status);
}

int gen_getLatchTempAlarm(rp_channel_t channel, bool* status) {

    CHECK_CHANNEL

    if (!rp_HPGetFastDACIsTempProtectionOrDefault())
        return RP_NOTS;

    return generate_getLatchTempAlarm(channel, status);
}

int gen_getRuntimeTempAlarm(rp_channel_t channel, bool* status) {

    CHECK_CHANNEL

    if (!rp_HPGetFastDACIsTempProtectionOrDefault())
        return RP_NOTS;

    return generate_getRuntimeTempAlarm(channel, status);
}

int gen_setGainOut(rp_channel_t channel, rp_gen_gain_t mode) {

    CHECK_CHANNEL

    if (!rp_HPGetIsGainDACx5OrDefault())
        return RP_NOTS;

    rp_gen_gain_t* gain = &g_channels[channel].gain;
    int ch = (channel == RP_CH_1 ? RP_MAX7311_OUT1 : RP_MAX7311_OUT2);
    int status = rp_setGainOut_C(ch, mode == RP_GAIN_1X ? RP_GAIN_2V : RP_GAIN_10V);
    if (status == RP_OK) {
        *gain = mode;
    } else {
        return status;
    }

    // Checking values ​​before installation in FPGA
    auto ret = gen_setAmplitudeCheck(channel, g_channels[channel].amplitude);
    if (ret) {
        return ret;
    }

    ret = gen_setOffsetCheck(channel, g_channels[channel].offset);
    if (ret) {
        return ret;
    }

    ret = gen_setAmplitude(channel, g_channels[channel].amplitude);
    if (ret != RP_OK) {
        return ret;
    }

    ret = gen_setOffset(channel, g_channels[channel].offset);
    if (ret != RP_OK) {
        return ret;
    }
    ret = gen_setInitGenValue(channel, g_channels[channel].initValue);
    if (ret != RP_OK) {
        return ret;
    }
    ret = gen_setBurstLastValue(channel, g_channels[channel].burstLastValue);
    if (ret != RP_OK) {
        return ret;
    }

    return RP_OK;
}

int gen_getGainOut(rp_channel_t channel, rp_gen_gain_t* status) {

    CHECK_CHANNEL

    *status = g_channels[channel].gain;
    return RP_OK;
}

int gen_SetExtTriggerDebouncerUs(double value) {
    if (!(value >= 0))  // NaN too
        return RP_EIPV;

    double sp = 0;
    int ret = gen_GetDACSamplePeriod(&sp);
    if (ret != RP_OK) {
        return ret;
    }
    // rounded, not cut; checked before the conversion (a huge value would wrap to 0 = off)
    const double ticks = std::round((value * 1000.0) / sp);
    if (!(ticks <= GEN_DEBAUNCER_MASK)) {  // the 20 bits of the register; inf too
        return RP_EIPV;
    }
    return generate_SetTriggerDebouncer((uint32_t)ticks);
}

int gen_GetExtTriggerDebouncerUs(double* value) {
    double sp = 0;
    int ret = gen_GetDACSamplePeriod(&sp);
    if (ret != RP_OK) {
        return ret;
    }
    uint32_t samples = 0;
    generate_GetTriggerDebouncer(&samples);
    *value = (samples * sp) / 1000.0;
    return RP_OK;
}

int gen_setLoadMode(rp_channel_t channel, rp_gen_load_mode_t mode) {
    CHECK_CHANNEL
    g_channels[channel].load_mode = mode;
    return RP_OK;
}

int gen_getLoadMode(rp_channel_t channel, rp_gen_load_mode_t* mode) {
    CHECK_CHANNEL
    *mode = g_channels[channel].load_mode;
    return RP_OK;
}

int gen_axi_SetEnable(rp_channel_t channel, bool enable) {

    CHECK_CHANNEL
    if (enable) {
        // without a reserved region the DMA would read from address 0 (the reset value)
        if (g_channels[channel].axi_mem_reserved_index == 0) {
            ERROR_LOG("Memory not reserved: rp_GenAxiReserveMemory first.")
            return RP_EOOR;
        }
    }

    auto ret = generate_axi_SetEnable(channel, enable);

    if (ret == RP_OK) {
        if (g_channels[channel].useLastSample) {
            gen_setBurstLastValue(channel, g_channels[channel].burstLastValue);
        }
    }

    return ret;
}

int gen_axi_GetEnable(rp_channel_t channel, bool* enable) {

    CHECK_CHANNEL

    return generate_axi_GetEnable(channel, enable);
}

int gen_axi_GetBufferAddress(rp_channel_t channel, uint32_t* start, uint32_t* end) {

    CHECK_CHANNEL

    ECHECK(generate_axi_GetStartAddress(channel, start))
    ECHECK(generate_axi_GetEndAddress(channel, end))
    *end += 8;  // gen_axi_ReserveMemory writes the end address - 8
    return RP_OK;
}

int gen_axi_ReserveMemory(rp_channel_t channel, uint32_t start, uint32_t end) {

    CHECK_CHANNEL

    ECHECK(axi_initManager())

    // the arguments first: a wrong call keeps the region the channel has
    if ((uint64_t)start + 8 >= end) {
        ERROR_LOG("The start address may be greater than the end address.")
        return RP_EOOR;
    }

    int size = end - start;
    if (size % 0x80) {
        ERROR_LOG("Memory size must be a multiple of 0x80.")
        return RP_EOOR;
    }

    axi_releaseMemory(g_channels[channel].axi_mem_reserved_index);
    g_channels[channel].axi_mem_reserved_index = 0;
    g_channels[channel].axi_reserved_samples_count = 0;
    uint64_t index = 0;
    ECHECK(axi_reserveMemory(start, end - start, &index))
    g_channels[channel].axi_mem_reserved_index = index;
    g_channels[channel].axi_reserved_samples_count = size / 2;
    generate_axi_SetStartAddress(channel, start);
    generate_axi_SetEndAddress(channel, end - 8);
    return RP_OK;
}

int gen_axi_ReleaseMemory(rp_channel_t channel) {

    CHECK_CHANNEL

    axi_releaseMemory(g_channels[channel].axi_mem_reserved_index);
    g_channels[channel].axi_mem_reserved_index = 0;
    return RP_OK;
}

int gen_axi_SetDecimation(rp_channel_t channel, uint32_t decimation) {

    CHECK_CHANNEL

    if (decimation == 0 || decimation >= 65536)
        return RP_EOOR;

    return generate_axi_SetDecimation(channel, decimation);
}

int gen_axi_GetDecimation(rp_channel_t channel, uint32_t* decimation) {

    CHECK_CHANNEL

    return generate_axi_GetDecimation(channel, decimation);
}

int gen_axi_WriteWaveform(rp_channel_t channel, float* data, uint32_t length) {

    CHECK_CHANNEL

    if (g_channels[channel].axi_mem_reserved_index == 0) {
        ERROR_LOG("Memory not reserved.")
        return RP_EOOR;
    }

    bool is_sign = false;
    if (rp_HPGetFastDACIsSigned(&is_sign) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC sign value");
        return RP_NOTS;
    }

    uint8_t bits = 0;
    if (rp_HPGetFastDACBits(&bits) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC bits\n");
        return RP_NOTS;
    }

    uint16_t* buffer = NULL;
    uint32_t size = 0;
    if (axi_getMapped(g_channels[channel].axi_mem_reserved_index, &buffer, &size) == RP_OK) {
        if (size / 2 != length) {
            WARNING("Input buffer size does not match memory size")
        }
        if (size / 2 < length) {
            ERROR_LOG("The input buffer is larger than the reserved memory.")
            return RP_EOOR;
        }

        for (uint32_t i = 0; i < length; i++) {
            // -1..1 of the full scale (times the amplitude), as the buffer of the channel; the
            // volts of the output full scale were checked, while the codes take 1.0 (D20)
            if (!(data[i] >= (is_sign ? -1.0f : 0.0f) && data[i] <= 1.0f)) {
                ERROR_LOG("The signal is out of %d..1 (of the full scale)", is_sign ? -1 : 0);
                return RP_ENN;
            }
            buffer[i] = cmn_convertToCnt(data[i], bits, 1.0, is_sign, 1, 0);
            if (i + 1 == length) {
                g_channels[channel].axiLastValue = data[i];
            }
        }
        if (g_channels[channel].useLastSample) {
            gen_setBurstLastValue(channel, g_channels[channel].burstLastValue);
        }
        return RP_OK;
    } else {
        ERROR_LOG("Error getting memory region.");
    }
    return RP_EOOR;
}

int gen_axi_WriteWaveform(rp_channel_t channel, uint32_t offset, float* data, uint32_t length) {
    CHECK_CHANNEL

    if (g_channels[channel].axi_mem_reserved_index == 0) {
        ERROR_LOG("Memory not reserved.")
        return RP_EOOR;
    }

    bool is_sign = false;
    if (rp_HPGetFastDACIsSigned(&is_sign) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC sign value");
        return RP_NOTS;
    }

    uint8_t bits = 0;
    if (rp_HPGetFastDACBits(&bits) != RP_HP_OK) {
        ERROR_LOG("Can't get fast DAC bits");
        return RP_NOTS;
    }

    uint16_t* buffer = NULL;
    uint32_t size = 0;
    if (axi_getMapped(g_channels[channel].axi_mem_reserved_index, &buffer, &size) == RP_OK) {
        if ((uint64_t)size / 2 < (uint64_t)offset + length) {
            ERROR_LOG("The input buffer + offset is larger than the reserved memory.")
            return RP_EOOR;
        }

        for (uint32_t x = 0; x < length; x++) {
            if (!(data[x] >= (is_sign ? -1.0f : 0.0f) && data[x] <= 1.0f)) {
                ERROR_LOG("The signal is out of %d..1 (of the full scale)", is_sign ? -1 : 0);
                return RP_ENN;
            }
            buffer[x + offset] = cmn_convertToCnt(data[x], bits, 1.0, is_sign, 1, 0);
            if (x + 1 == length) {
                g_channels[channel].axiLastValue = data[x];
            }
        }
        if (g_channels[channel].useLastSample) {
            gen_setBurstLastValue(channel, g_channels[channel].burstLastValue);
        }
        return RP_OK;
    } else {
        ERROR_LOG("Error getting memory region.");
    }
    return RP_EOOR;
}