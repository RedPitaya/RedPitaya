/**
 * @brief BodeHw on the board: librpapp (bodeApp.h) and librp, the calls of the old tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "bode_hw.h"
#include "bodeApp.h"
#include "rp.h"

namespace bodetool {

namespace {

class BoardBodeHw final : public BodeHw {
   public:
    auto readCalibration() -> bool override { return rpApp_BaReadCalibration() == RP_OK; }
    auto resetCalibration() -> void override { rpApp_BaResetCalibration(); }
    auto writeCalibration(float freq, float gainDb, float phaseDeg) -> int override { return rpApp_BaWriteCalib(freq, gainDb, phaseDeg); }
    auto calibGain(float freq, float gainDb) -> float override { return rpApp_BaCalibGain(freq, gainDb); }
    auto calibPhase(float freq, float phaseDeg) -> float override { return rpApp_BaCalibPhase(freq, phaseDeg); }

    auto init() -> int override {
        int ret = rp_Init();
        if (ret != RP_OK) {
            return ret;
        }
        m_init = true;
        ret = rpApp_BaInit();
        if (ret != RP_OK) {
            return ret;
        }
        return rpApp_BaSafeThreadAcqPrepare();
    }

    auto release() -> void override {
        if (m_init) {
            rp_Release();
            rpApp_BaRelease();
            m_init = false;
        }
    }

    auto measure(float amplitude, float offset, int periods, float freq, float probe, float* gainDb, float* phaseDeg) -> bool override {
        return rpApp_BaGetAmplPhase(RP_BA_LOGIC_TRAP, amplitude, offset, periods, m_buffer, gainDb, phaseDeg, freq, probe, 0) != RP_EOOR;
    }

    auto outputOff() -> void override {
        rp_GenAmp(RP_CH_1, 0);
        rp_GenOffset(RP_CH_1, 0);
        rp_GenOutDisable(RP_CH_1);
    }

   private:
    rp_ba_buffer_t m_buffer{ADC_BUFFER_SIZE};
    bool m_init = false;
};

}  // namespace

auto boardHw() -> BodeHw& {
    static BoardBodeHw hw;
    return hw;
}

}  // namespace bodetool
