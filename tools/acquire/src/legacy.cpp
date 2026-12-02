/**
 *
 * @brief Red Pitaya simple signal acquisition utility.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <unistd.h>
#include <iostream>
#include <vector>

#include "api250-12/rp-spi.h"
#include "common/version.h"
#include "legacy.h"
#include "options.h"
#include "rp.h"
#include "rp_hw_calib.h"

/** Program name */
const char* g_argv0 = NULL;

rp_channel_trigger_t getTrigChByTrigSource(rp_acq_trig_src_t src) {

    switch (src) {
        case RP_TRIG_SRC_NOW:
            return RP_T_CH_1;

        case RP_TRIG_SRC_CHA_PE:
        case RP_TRIG_SRC_CHA_NE:
        case RP_TRIG_SRC_CHA_AE:
            return RP_T_CH_1;

        case RP_TRIG_SRC_CHB_PE:
        case RP_TRIG_SRC_CHB_NE:
        case RP_TRIG_SRC_CHB_AE:
            return RP_T_CH_2;

        case RP_TRIG_SRC_CHC_PE:
        case RP_TRIG_SRC_CHC_NE:
        case RP_TRIG_SRC_CHC_AE:
            return RP_T_CH_3;

        case RP_TRIG_SRC_CHD_PE:
        case RP_TRIG_SRC_CHD_NE:
        case RP_TRIG_SRC_CHD_AE:
            return RP_T_CH_4;

        case RP_TRIG_SRC_EXT_PE:
        case RP_TRIG_SRC_EXT_NE:
        case RP_TRIG_SRC_EXT_AE:
            return RP_T_CH_EXT;
        default:
            WARNING("Unknown trigger")
            return RP_T_CH_1;
    }
}

typedef struct {
    uint32_t aa;
    uint32_t bb;
    uint32_t pp;
    uint32_t kk;
} ecu_shape_filter_t;

/** The old acquire, unchanged: the forms of the production scripts (main.cpp chooses it) */
int legacyMain(int argc, char* argv[]) {

    g_argv0 = argv[0];
    auto option = parse(argc, argv);

    if (option.error || option.showHelp || option.showVersion) {
        usage(g_argv0);
        return -1;
    }

    auto model = getModel();
    if (model == RP_250_12) {
        if (!option.disableReset) {
            rp_spi_fpga::rp_spi_load_via_fpga("/opt/redpitaya/lib/configs/AD9613BCPZ-250.xml");
        }
    }

    if (model == RP_125_LL) {
        if (!option.disableReset) {
            rp_spi_fpga::rp_spi_load_via_fpga("/opt/redpitaya/lib/configs/ADC3664-125.xml");
        }
    }

    if (model == RP_65_LL) {
        if (!option.disableReset) {
            rp_spi_fpga::rp_spi_load_via_fpga("/opt/redpitaya/lib/configs/ADC3663-65.xml");
        }
    }

    if (option.enableDebug) {
        rp_EnableDebugReg();
    }

    if (rp_InitReset(option.reset_hk) != RP_OK) {
        fprintf(stderr, "Error init rp api\n");
        return -1;
    }
    uint32_t axi_start, axi_size;
    rp_AcqAxiGetMemoryRegion(&axi_start, &axi_size);

    if (option.enableAXI) {
        if (option.dataSize > (axi_size / (2 * getChannels()))) {
            fprintf(stderr, "[Error] Data size must be less than %i\n", (axi_size / (2 * getChannels())));  // /2 because of 16bit data /2 because of 2 channels
            usage(g_argv0);
            return -1;
        }
    } else {
        if (option.dataSize > ADC_BUFFER_SIZE) {
            fprintf(stderr, "[Error] Data size must be less than %i\n", ADC_BUFFER_SIZE);
            usage(g_argv0);
            return -1;
        }
    }

    if (option.enableAXI) {
        rp_AcqResetFpga();
    }

    rp_AcqSet16BitMode(option.enable16BitMode);

    if (rp_CalibInit() != RP_HW_CALIB_OK) {
        fprintf(stderr, "Error init calibration\n");
        return -1;
    }

    uint8_t channels = 0;
    if (rp_HPGetFastADCChannelsCount(&channels) != RP_HP_OK) {
        fprintf(stderr, "[Error:getRawBuffer] Can't get fast ADC channels count\n");
        return -1;
    }

    rp_calib_params_t calib;
    if (!option.disableCalibration) {
        calib = rp_GetCalibrationSettings();
    } else {
        calib = rp_GetDefaultUniCalibrationSettings();
    }

    if (rp_HPGetFastADCIsFilterPresentOrDefault()) {
        if (!option.enableEqualization) {
            for (int i = 0; i < calib.fast_adc_count_1_1; ++i) {
                calib.fast_adc_filter_1_1[i].aa = 0;
                calib.fast_adc_filter_1_1[i].bb = 0;
            }

            for (int i = 0; i < calib.fast_adc_count_1_20; ++i) {
                calib.fast_adc_filter_1_20[i].aa = 0;
                calib.fast_adc_filter_1_20[i].bb = 0;
            }
        }

        if (!option.enableShaping) {

            for (int i = 0; i < calib.fast_adc_count_1_1; ++i) {
                calib.fast_adc_filter_1_1[i].pp = 0;
                calib.fast_adc_filter_1_1[i].kk = 0xffffff;
            }

            for (int i = 0; i < calib.fast_adc_count_1_20; ++i) {
                calib.fast_adc_filter_1_20[i].pp = 0;
                calib.fast_adc_filter_1_20[i].kk = 0xffffff;
            }
        }
    }

    for (int i = 0; i < channels; i++) {
        rp_AcqSetBypassFilter((rp_channel_t)i, option.bypassFilter);
    }
    rp_CalibrationSetParams(calib);

    for (int i = 0; i < channels; i++) {
        if (rp_HPGetIsCalibInFPGAOrDefault()) {
            rp_AcqSetCalibInFPGA((rp_channel_t)i);
        }

        if (rp_HPGetFastADCIsAC_DCOrDefault()) {
            rp_AcqSetAC_DC((rp_channel_t)i, option.ac_dc_mode[i]);
        }
        rp_AcqSetGain((rp_channel_t)i, option.attenuator_mode[i]);
    }

    rp_channel_t axi_trig_ch = (rp_channel_t)getTrigChByTrigSource(option.trigger_mode);

    if (option.enableAXI) {
        rp_AcqAxiSetDecimationFactor(option.decimation);
        for (int i = 0; i < channels; i++) {
            rp_AcqAxiSetTriggerDelay((rp_channel_t)i, option.dataSize);
            rp_AcqAxiSetBufferSamples((rp_channel_t)i, axi_start + axi_size / 2 * i, option.dataSize);
            if (rp_AcqAxiEnable((rp_channel_t)i, true) != RP_OK) {
                fprintf(stderr, "Error: Can't enable AXI for channel %d\n", i + 1);
                return -1;
            }
        }
    }

    rp_AcqSetDecimationFactor(option.decimation);

    rp_AcqSetTriggerDelayDirect(option.dataSize);
    if (getTrigChByTrigSource(option.trigger_mode) != RP_T_CH_EXT) {
        rp_AcqSetTriggerLevel(getTrigChByTrigSource(option.trigger_mode), option.trigger_level);
    } else {
        rp_SetExternalTriggerLevel(option.trigger_level);
    }

    rp_AcqStart();
    rp_AcqSetTriggerSrc(option.trigger_mode);

    bool fillState = false;
    rp_acq_trig_state_t trig_state = RP_TRIG_STATE_WAITING;

    if (option.intMode) {
        ECHECK(rp_AcqIntTriggerRead(-1))
        ECHECK(rp_AcqIntFillRead(-1))
    } else {
        while (1) {
            rp_AcqGetTriggerState(&trig_state);
            if (trig_state == RP_TRIG_STATE_TRIGGERED) {
                break;
            } else {
                usleep(1);
            }
        }
        while (!fillState) {
            if (option.enableAXI) {
                rp_AcqAxiGetBufferFillState(axi_trig_ch, &fillState);
            } else {
                rp_AcqGetBufferFillState(&fillState);
            }
        }
    }

    rp_AcqStop();

    uint32_t pos = 0;
    uint32_t acq_u_size = option.dataSize;
    if (option.enableAXI) {
        rp_AcqAxiGetWritePointerAtTrig(axi_trig_ch, &pos);
    } else {
        rp_AcqGetWritePointerAtTrig(&pos);
    }
    pos = (pos + option.offset + ADC_BUFFER_SIZE) % ADC_BUFFER_SIZE;
    int start_ch = 0;
    int end_ch = channels - 1;
    auto size = MAX(ADC_BUFFER_SIZE, option.dataSize);
    if (option.showInVolt) {
        std::vector<float> buffers[4];
        for (auto i = start_ch; i <= end_ch; i++) {
            buffers[i].resize(size);
            auto ch = (rp_channel_t)i;
            if (option.enableAXI) {
                rp_AcqAxiGetDataV(ch, pos, &acq_u_size, buffers[i].data());
            } else {
                rp_AcqGetDataV(ch, pos, &acq_u_size, buffers[i].data());
            }
        }
        if (option.avg) {
            float avg[4] = {0, 0, 0, 0};
            for (uint32_t i = 0; i < option.dataSize; i++) {
                for (auto j = start_ch; j <= end_ch; j++) {
                    avg[j] += buffers[j][i];
                }
            }
            bool printSeparator = false;
            for (auto j = start_ch; j <= end_ch; j++) {
                if (printSeparator) {
                    fprintf(stdout, " ");
                }
                fprintf(stdout, "%f", avg[j] / (float)option.dataSize);
                printSeparator = true;
            }
            fprintf(stdout, "\n");
        } else {
            for (uint32_t i = 0; i < option.dataSize; i++) {
                bool printSeparator = false;
                for (auto j = start_ch; j <= end_ch; j++) {
                    if (printSeparator) {
                        fprintf(stdout, " ");
                    }
                    fprintf(stdout, "%f", buffers[j][i]);
                    printSeparator = true;
                }
                fprintf(stdout, "\n");
            }
        }

    } else {
        std::vector<int16_t> buffers[4];
        for (auto i = start_ch; i <= end_ch; i++) {
            buffers[i].resize(size);
            auto ch = (rp_channel_t)i;
            if (option.enableAXI) {
                rp_AcqAxiGetDataRaw(ch, pos, &acq_u_size, buffers[i].data());
            } else {
                if (option.disableCalibration)
                    rp_AcqGetDataRaw(ch, pos, &acq_u_size, buffers[i].data());
                else
                    rp_AcqGetDataRawWithCalib(ch, pos, &acq_u_size, buffers[i].data());
            }
        }

        const char* format_str = (option.showInHex == false) ? "%7d" : "0x%08X";
        if (option.avg) {
            int64_t avg[4] = {0, 0, 0, 0};
            for (uint32_t i = 0; i < option.dataSize; i++) {
                for (auto j = start_ch; j <= end_ch; j++) {
                    avg[j] += buffers[j][i];
                }
            }
            bool printSeparator = false;
            for (auto j = start_ch; j <= end_ch; j++) {
                if (printSeparator) {
                    fprintf(stdout, " ");
                }
                fprintf(stdout, format_str, (int32_t)(avg[j] / (int64_t)option.dataSize));
                printSeparator = true;
            }
            fprintf(stdout, "\n");
        } else {
            for (uint32_t i = 0; i < option.dataSize; i++) {
                bool printSeparator = false;
                for (auto j = start_ch; j <= end_ch; j++) {
                    if (printSeparator) {
                        fprintf(stdout, " ");
                    }
                    fprintf(stdout, format_str, buffers[j][i]);
                    printSeparator = true;
                }
                fprintf(stdout, "\n");
            }
        }
    }

    if (option.enableAXI) {
        for (int i = 0; i < channels; i++)
            rp_AcqAxiEnable((rp_channel_t)i, false);
    }

    if (rp_Release() != RP_OK) {
        fprintf(stderr, "Error release rp api\n");
        return -1;
    }
    return 0;
}
