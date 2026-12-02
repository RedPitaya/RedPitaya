/**
 * @brief Hw on the board: librp, librp-arb, hw-profiles, the 250-12 SPI.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "api250-12/rp-spi.h"
#include "common/rp_arb.h"
#include "hw.h"
#include "rp_hw-profiles.h"
#include "rp_hw_calib.h"

namespace rp::scope {

namespace {

class LibrpHw final : public Hw {
   public:
#include "hw_override_gen.inc"

    auto init(bool debugRegisters) -> int override {
        if (debugRegisters) {
            rp_EnableDebugReg();
        }
        return rp_InitReset(false);
    }
    auto release() -> void override { rp_Release(); }

    auto calibInit() -> int override { return rp_CalibInit(); }

    auto applyGenCalibration(bool useBoard) -> int override {
        rp_calib_params_t calib = useBoard ? rp_GetCalibrationSettings() : rp_GetDefaultCalibrationSettings();
        return rp_CalibrationSetParams(calib);
    }

    auto applyAcqCalibration(bool useBoard, bool equalization, bool shaping) -> int override {
        // as the old acquire: the filter coefficients of the calibration, switched off unless asked
        rp_calib_params_t calib = useBoard ? rp_GetCalibrationSettings() : rp_GetDefaultUniCalibrationSettings();
        if (rp_HPGetFastADCIsFilterPresentOrDefault()) {
            if (!equalization) {
                for (int i = 0; i < calib.fast_adc_count_1_1; ++i) {
                    calib.fast_adc_filter_1_1[i].aa = 0;
                    calib.fast_adc_filter_1_1[i].bb = 0;
                }
                for (int i = 0; i < calib.fast_adc_count_1_20; ++i) {
                    calib.fast_adc_filter_1_20[i].aa = 0;
                    calib.fast_adc_filter_1_20[i].bb = 0;
                }
            }
            if (!shaping) {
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
        return rp_CalibrationSetParams(calib);
    }

    auto arbNames() -> std::vector<std::string> override {
        std::vector<std::string> names;
        rp_ARBInit();
        uint32_t count = 0;
        if (rp_ARBGetCount(&count) != 0) {
            return names;
        }
        for (uint32_t i = 0; i < count; ++i) {
            std::string name;
            bool valid = false;
            if (rp_ARBGetName(i, &name) == 0 && rp_ARBIsValid(name, &valid) == 0 && valid) {
                names.push_back(name);
            }
        }
        return names;
    }

    auto arbSignal(const std::string& name, std::vector<float>& out) -> int override {
        out.assign(DAC_BUFFER_SIZE, 0.0f);
        uint32_t size = 0;
        const int r = rp_ARBGetSignalByName(name, out.data(), &size);
        out.resize(r == 0 ? size : 0);
        return r;
    }

    auto configureAdcChip() -> void override {
        rp_HPeModels_t model = STEM_125_14_v1_0;
        if (rp_HPGetModel(&model) != RP_HP_OK) {
            return;
        }
        switch (model) {
            case STEM_250_12_v1_0:
            case STEM_250_12_v1_1:
            case STEM_250_12_v1_2:
            case STEM_250_12_v1_2a:
            case STEM_250_12_v1_2b:
            case STEM_250_12_120:
                rp_spi_fpga::rp_spi_load_via_fpga("/opt/redpitaya/lib/configs/AD9613BCPZ-250.xml");
                break;
            default:
                break;  // the other ADC chips are configured at the boot (startup.sh)
        }
    }

    auto adcFullScaleV(float* value) -> int override { return rp_HPGetHWADCFullScale(value); }
    auto adcFilterPresent() -> bool override { return rp_HPGetFastADCIsFilterPresentOrDefault(); }
    auto adcCalibInFpga() -> bool override { return rp_HPGetIsCalibInFPGAOrDefault(); }
};

#include "hw_librp_gen.inc"

}  // namespace

auto boardHw() -> Hw& {
    static LibrpHw hw;
    return hw;
}

}  // namespace rp::scope
