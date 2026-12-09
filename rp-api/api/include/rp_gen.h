/**
 * $Id: $
 *
 * @file rp_gen.h
 * @brief Red Pitaya library API interface
 *
 * @Author Red Pitaya
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef __RP_GEN_H
#define __RP_GEN_H

#include <stdbool.h>
#include <stdint.h>
#include <vector>
#include "rp_enums.h"

/** @name Generate
*/
///@{

/**
* Sets generate to default values.
*/
int rp_GenReset();

/**
* Enables output
* @param channel Channel A or B which we want to enable
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenOutEnable(rp_channel_t channel);

/**
* Runs/Stops two channels synchronously
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenOutEnableSync(bool enable);

/**
* Disables output.
* The DC offset stays on a disabled output (the FPGA adds it after the output switch): for 0 V set
* the amplitude and the offset to 0 as well.
* @param channel Channel A or B which we want to disable
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenOutDisable(rp_channel_t channel);

/**
* Gets value true if channel is enabled otherwise return false.
* @param channel Channel A or B.
* @param value Pointer where value will be returned
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenOutIsEnabled(rp_channel_t channel, bool* value);

/**
* Sets the amplitude multiplier to 1 and the offset to 0, taking into account the calibration. This is necessary so that the signal from the buffer is fed to the generator without changes.
* @param channel Channel A or B for which we want to set amplitude and offset
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSetAmplitudeAndOffsetOrigin(rp_channel_t channel);

/**
* Sets channel signal peak to peak amplitude.
* @param channel Channel A or B for which we want to set amplitude
* @param amplitude Amplitude of the generated signal. From 0 to max value. Max amplitude is 1
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenAmp(rp_channel_t channel, float amplitude);

/**
* Gets channel signal peak to peak amplitude.
* @param channel Channel A or B for which we want to get amplitude.
* @param amplitude Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetAmp(rp_channel_t channel, float* amplitude);

/**
* Sets DC offset of the signal. signal = signal + DC_offset.
* @param channel Channel A or B for which we want to set DC offset.
* @param offset DC offset of the generated signal. Max offset is 2.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenOffset(rp_channel_t channel, float offset);

/**
* Gets DC offset of the signal.
* @param channel Channel A or B for which we want to get amplitude.
* @param offset Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetOffset(rp_channel_t channel, float* offset);

/**
* Sets channel signal frequency.
* A running channel takes the new frequency (and a new length of an arbitrary waveform) only on a
* trigger: rp_GenResetTrigger (this channel) or rp_GenSynchronise (both). On the 250-12 the FPGA takes
* it only while the channel is idle.
* @param channel Channel A or B for which we want to set frequency.
* @param frequency Frequency of the generated signal in Hz, above 0 (0, below 0 or not a number: RP_EOOR).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenFreq(rp_channel_t channel, float frequency);

/**
* Sets channel signal frequency in fpga without reset generator and rebuild signal.
* @param channel Channel A or B for which we want to set frequency.
* @param frequency Frequency of the generated signal in Hz.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenFreqDirect(rp_channel_t channel, float frequency);

/**
* Gets channel signal frequency.
* @param channel Channel A or B for which we want to get frequency.
* @param frequency Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetFreq(rp_channel_t channel, float* frequency);

/**
* Sets channel sweep signal start frequency.
* @param channel Channel A or B for which we want to set frequency.
* @param frequency Frequency of the generated signal in Hz.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSweepStartFreq(rp_channel_t channel, float frequency);

/**
* Gets channel sweep signal start frequency.
* @param channel Channel A or B for which we want to get frequency.
* @param frequency Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetSweepStartFreq(rp_channel_t channel, float* frequency);

/**
* Sets channel sweep signal end frequency.
* @param channel Channel A or B for which we want to set frequency.
* @param frequency Frequency of the generated signal in Hz.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSweepEndFreq(rp_channel_t channel, float frequency);

/**
* Gets channel sweep signal end frequency.
* @param channel Channel A or B for which we want to get frequency.
* @param frequency Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetSweepEndFreq(rp_channel_t channel, float* frequency);

/**
* Sets channel signal phase. This shifts the signal in time.
* @param channel Channel A or B for which we want to set phase.
* @param phase Phase in degrees of the generated signal, -360..360. The buffer is rotated: a positive phase
* delays the waveform (sin(wt - phase)); a sweep adds it (sin(... + phase)); an arbitrary waveform ignores it.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenPhase(rp_channel_t channel, float phase);

/**
* Gets channel signal phase.
* @param channel Channel A or B for which we want to get phase.
* @param phase Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetPhase(rp_channel_t channel, float* phase);

/**
* Sets channel signal waveform. This determines how the signal looks.
* @param channel Channel A or B for which we want to set waveform type.
* @param form Wave form of the generated signal [SINE, SQUARE, TRIANGLE, SAWTOOTH, PWM, DC, ARBITRARY, SWEEP].
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenWaveform(rp_channel_t channel, rp_waveform_t type);

/**
* Gets channel signal waveform.
* @param channel Channel A or B for which we want to get waveform.
* @param type Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetWaveform(rp_channel_t channel, rp_waveform_t* type);

/**
 * @brief Gets a pointer to the raw waveform buffer.
 *
 * Provides access to the vector containing the voltage samples for the specified channel.
 *
 * @param channel Channel A or B for which we want to get the waveform data.
 * @param data_waveform Pointer to a constant pointer that will be set to the internal vector of float samples.
 * @return If the function is successful, the return value is RP_OK.
 * If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
 */
int rp_GenGetWaveformDataV(rp_channel_t channel, const std::vector<float>** data_waveform);

/**
* Sets the generation mode for the sweep signal.
* @param channel Channel A or B for which we want to set waveform type.
* @param mode Mode of the generated signal [RP_GEN_SWEEP_MODE_LINEAR, RP_GEN_SWEEP_MODE_LOG].
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSweepMode(rp_channel_t channel, rp_gen_sweep_mode_t mode);

/**
* Gets the generation mode for the sweep signal.
* @param channel Channel A or B for which we want to get waveform.
* @param mode Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetSweepMode(rp_channel_t channel, rp_gen_sweep_mode_t* mode);

/**
* Sets the direction of frequency change for sweep.
* @param channel Channel A or B for which we want to set waveform type.
* @param mode Wave form of the generated signal [RP_GEN_SWEEP_DIR_NORMAL, RP_GEN_SWEEP_DIR_UP_DOWN].
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSweepDir(rp_channel_t channel, rp_gen_sweep_dir_t mode);

/**
* Gets the direction of frequency change for sweep.
* @param channel Channel A or B for which we want to get waveform.
* @param mode Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetSweepDir(rp_channel_t channel, rp_gen_sweep_dir_t* mode);

/**
* Sets user defined waveform.
* @param channel Channel A or B for which we want to set waveform.
* @param waveform User defined wave form, -1..1 of the amplitude (rp_GenAmp).
* @param size Length of waveform: 1..16384 (DAC_BUFFER_SIZE), else RP_EOOR.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenArbWaveform(rp_channel_t channel, float* waveform, int size);

/**
* Sets user defined waveform.
* @param channel Channel A or B for which we want to set waveform.
* @param np_buffer User defined wave form, where min is -1V and max is 1V.
* @param size Length of waveform.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenArbWaveformNP(rp_channel_t channel, float* np_buffer, int size);

/**
* Gets user defined waveform.
* @param channel Channel A or B for which we want to get waveform.
* @param waveform Pointer where waveform will be returned.
* @param size Size of the input array.
* @param size_out Returns the size of the signal
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetArbWaveform(rp_channel_t channel, float* waveform, int size, uint32_t* size_out);

/**
* Gets user defined waveform.
* @param channel Channel A or B for which we want to get waveform.
* @param waveform Pointer where waveform will be returned.
* @param size Size of the input array.
* @param size_out Returns the size of the signal
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetArbWaveformNP(rp_channel_t channel, float* np_buffer, int size, uint32_t* size_out);

/**
* Sets duty cycle of PWM signal.
* @param channel Channel A or B for which we want to set duty cycle.
* @param ratio The part of the period the signal is HIGH: a fraction 0..1 (0.5 = 50 %), else RP_EOOR.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenDutyCycle(rp_channel_t channel, float ratio);

/**
* Gets duty cycle of PWM signal.
* @param channel Channel A or B for which we want to get duty cycle.
* @param ratio Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetDutyCycle(rp_channel_t channel, float* ratio);

/**
* Sets rise time of square signal.
* @param channel Channel A or B for which we want to set rise time.
* @param time Rise time in microseconds.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenRiseTime(rp_channel_t channel, float time);

/**
* Gets rise time of square signal.
* @param channel Channel A or B for which we want to set rise time.
* @param time Rise time in microseconds.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetRiseTime(rp_channel_t channel, float* time);

/**
 * Sets fall time of square signal.
 * @param channel Channel A or B for which we want to set fall time.
 * @param time Fall time in microseconds.
 * @return If the function is successful, the return value is RP_OK.
 * If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
 */
int rp_GenFallTime(rp_channel_t channel, float time);

/**
 * Gets fall time of square signal.
 * @param channel Channel A or B for which we want to set fall time.
 * @param time Fall time in microseconds.
 * @return If the function is successful, the return value is RP_OK.
 * If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
 */
int rp_GenGetFallTime(rp_channel_t channel, float* time);

/**
* Sets generation mode.
* @param channel Channel A or B for which we want to set generation mode.
* @param mode Type of signal generation (CONTINUOUS, BURST, STREAM).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenMode(rp_channel_t channel, rp_gen_mode_t mode);

/**
* Gets generation mode.
* @param channel Channel A or B for which we want to get generation mode.
* @param mode Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetMode(rp_channel_t channel, rp_gen_mode_t* mode);

/**
* Sets number of generated waveforms in a burst.
* @param channel Channel A or B for which we want to set number of generated waveforms in a burst.
* @param num Number of generated waveforms. If -1 a continuous signal will be generated.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenBurstCount(rp_channel_t channel, int num);

/**
* Gets number of generated waveforms in a burst.
* @param channel Channel A or B for which we want to get number of generated waveforms in a burst.
* @param num Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetBurstCount(rp_channel_t channel, int* num);

/**
* Enables or disables the use of the last sample value for signal generation.
* When enabled, the generator will use the last generated sample value as the initial value
* for the next waveform cycle or burst. This is useful for maintaining phase continuity
* between consecutive waveforms or for creating seamless transitions in arbitrary waveforms.
* @param channel Channel A or B for which to configure the last sample usage.
* @param enable Boolean value to enable (true) or disable (false) the use of last sample.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSetUseLastSample(rp_channel_t channel, bool enable);

/**
* Retrieves the current setting for using the last sample value in signal generation.
* This function returns whether the generator is configured to use the last generated
* sample value as the starting point for subsequent waveform cycles.
* @param channel Channel A or B for which to get the last sample usage setting.
* @param enable Pointer to a boolean variable where the current setting will be stored.
*        The value will be true if last sample usage is enabled, false if disabled.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetUseLastSample(rp_channel_t channel, bool* enable);

/**
* Sets the value to be set at the end of the generated signal in burst mode.
* The FPGA adds the DC offset (rp_GenOffset) to it: the output is amplitude + offset.
* @param channel Channel A or B for which we want to set number of generated waveforms in a burst.
* @param amplitude Amplitude level at the end of the signal (Volt).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenBurstLastValue(rp_channel_t channel, float amplitude);

/**
* Gets the value to be set at the end of the generated signal in burst mode.
* @param channel Channel A or B for which we want to get number of generated waveforms in a burst.
* @param amplitude Amplitude where value will be returned (Volt).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetBurstLastValue(rp_channel_t channel, float* amplitude);

/**
* The level of which is set by the generator after the outputs are turned on before the signal is generated.
* The FPGA adds the DC offset (rp_GenOffset) to it. On the SIGNALlab 250-12 the output was seen to stay at
* the offset before the first trigger.
* @param channel Channel A or B for which we want to set number of generated waveforms in a burst.
* @param amplitude Amplitude level at the end of the signal (Volt).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSetInitGenValue(rp_channel_t channel, float amplitude);

/**
* Gets the value of the initial signal level.
* @param channel Channel A or B for which we want to get number of generated waveforms in a burst.
* @param amplitude Amplitude where value will be returned (Volt).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetInitGenValue(rp_channel_t channel, float* amplitude);

/**
* Sets number of burst repetitions. This determines how many bursts will be generated.
* @param channel Channel A or B for which we want to set number of burst repetitions.
* @param repetitions Number of generated bursts. If 0x10000, infinite bursts will be generated.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenBurstRepetitions(rp_channel_t channel, int repetitions);

/**
* Gets number of burst repetitions.
* @param channel Channel A or B for which we want to get number of burst repetitions.
* @param repetitions Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetBurstRepetitions(rp_channel_t channel, int* repetitions);

/**
* Sets the time/period of one burst in microseconds. Period must be equal or greater than the time of one burst.
* If it is greater than the difference will be the delay between two consecutive bursts.
* @param channel Channel A or B for which we want to set burst period.
* @param period Time in microseconds.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenBurstPeriod(rp_channel_t channel, float period);

/**
* Gets the period of one burst in microseconds.
* @param channel Channel A or B for which we want to get burst period.
* @param period Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetBurstPeriod(rp_channel_t channel, float* period);

/**
* Sets the time/period of one burst in microseconds. Period must be equal or greater than the time of one burst.
* If it is greater than the difference will be the delay between two consecutive bursts.
* @param channel Channel A or B for which we want to set burst period.
* @param period Time in microseconds.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenBurstPeriodD(rp_channel_t channel, double period);

/**
* Gets the period of one burst in microseconds.
* @param channel Channel A or B for which we want to get burst period.
* @param period Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetBurstPeriodD(rp_channel_t channel, double* period);

/**
* Sets the period of one burst in ticks. The period must be equal to or greater than the duration of one burst.
* If the period is greater than the burst duration, the difference will be the delay between two consecutive bursts.
* @param channel Channel A or B for which we want to set the burst period.
* @param ticks Period value in ticks (clock cycles).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenBurstPeriodTicks(rp_channel_t channel, uint32_t ticks);

/**
* Gets the period of one burst in ticks.
* @param channel Channel A or B for which we want to get the burst period.
* @param ticks Pointer where the value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetBurstPeriodTicks(rp_channel_t channel, uint32_t* ticks);

/**
* Sets trigger source.
* @param channel Channel A or B for which we want to set trigger source.
* @param src Trigger source (INTERNAL, EXTERNAL_PE, EXTERNAL_NE, GATED_BURST).
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenTriggerSource(rp_channel_t channel, rp_trig_src_t src);

/**
* Gets trigger source.
* @param channel Channel A or B for which we want to get burst period.
* @param src Pointer where value will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetTriggerSource(rp_channel_t channel, rp_trig_src_t* src);

/**
* The generator is reset on both channels: the state machines of both restart (also the one of a channel
* that was not changed), then the enabled ones are triggered together. To restart one channel alone use
* rp_GenResetTrigger.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSynchronise();

/**
* The generator is reset on channels.
* @param channel Channel A or B
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenResetTrigger(rp_channel_t channel);

/**
* Emit trigger for selected channel
* @param channel Channel A or B
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenTriggerOnly(rp_channel_t channel);

/**
* Emit trigger for both channels simultaneously
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenTriggerOnlyBoth();

/**
* Reset the state machine for the selected channel.
* @param channel Channel A or B
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenResetChannelSM(rp_channel_t channel);

/**
* Sets the DAC protection mode from overheating. Only works with Redpitaya 250-12 otherwise returns RP_NOTS
* @param channel Channel A or B for which we want to set protection.
* @param enable Flag enabling protection mode.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_SetEnableTempProtection(rp_channel_t channel, bool enable);

/**
* Get status of DAC protection mode from overheating. Only works with Redpitaya 250-12 otherwise returns RP_NOTS
* @param channel Channel A or B for which we want to set protection.
* @param enable Pointer where the status will be returned.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GetEnableTempProtection(rp_channel_t channel, bool* enable);

/**
* Resets the flag indicating that the DAC is overheated. Only works with Redpitaya 250-12 otherwise returns RP_NOTS
* @param channel Channel A or B.
* @param status New status for the latch trigger.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_SetLatchTempAlarm(rp_channel_t channel, bool status);

/**
* Returns the status that there was an overheat. Only works with Redpitaya 250-12 otherwise returns RP_NOTS
* @param channel Channel A or B.
* @param status State of the latch trigger.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GetLatchTempAlarm(rp_channel_t channel, bool* status);

/**
* Returns the current DAC overheat status in real time. Only works with Redpitaya 250-12 otherwise returns RP_NOTS
* @param channel Channel A or B.
* @param status Get current state.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GetRuntimeTempAlarm(rp_channel_t channel, bool* status);

/**
* Sets the gain modes for output.
* Only works with Redpitaya 250-12 otherwise returns RP_NOTS
* @param channel Channel A or B.
* @param mode Set the gain mode.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenSetGainOut(rp_channel_t channel, rp_gen_gain_t mode);

/**
* Get the gain modes for output.
* Only works with Redpitaya 250-12 otherwise returns RP_NOTS
* @param channel Channel A or B.
* @param mode Get the gain mode.
* @return If the function is successful, the return value is RP_OK.
* If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
*/
int rp_GenGetGainOut(rp_channel_t channel, rp_gen_gain_t* mode);

/**
 * Sets ext. trigger debouncer for generation in Us (Value must be positive).
 * @param value Value in microseconds. (0.008 - 8338) Default value: 0.5 ms.
 * @return If the function is successful, the return value is RP_OK.
 * If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
 */
int rp_GenSetExtTriggerDebouncerUs(double value);

/**
 * Gets ext. trigger debouncer for generation in Us
 * @param value Return value in microseconds.
 * @return If the function is successful, the return value is RP_OK.
 * If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
 */
int rp_GenGetExtTriggerDebouncerUs(double* value);

/**
 * Gets the ext. trigger debouncer register of the generator as it is: DAC clocks (20 bits).
 * @param value Register value.
 * @return RP_OK; RP_EIPV for a null pointer; RP_NOTS on a model without DAC.
 */
int rp_GenGetExtTriggerDebouncerRaw(uint32_t* value);

/**
 * Sets the load mode for the generator output. Only works with Redpitaya 250-12 otherwise returns RP_NOTS
 * @param mode Load mode.
 * @return If the function is successful, the return value is RP_OK.
 * If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
 */
int rp_GenSetLoadMode(rp_channel_t channel, rp_gen_load_mode_t mode);

/**
 * Gets the load mode for the generator. Only works with Redpitaya 250-12 otherwise returns RP_NOTS
 * @param mode Return mode.
 * @return If the function is successful, the return value is RP_OK.
 * If the function is unsuccessful, the return value is any of RP_E* values that indicate an error.
 */
int rp_GenGetLoadMode(rp_channel_t channel, rp_gen_load_mode_t* mode);

///@}

#endif  //__RP_GEN_H