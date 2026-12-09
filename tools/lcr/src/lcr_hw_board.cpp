/**
 * @brief LcrHw on the board: librpapp_lcr (lcrApp.h) and librp, the calls of the old tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "apiApp/lcrApp.h"
#include "lcr_hw.h"
#include "rp.h"

namespace lcrtool {

namespace {

class BoardLcrHw final : public LcrHw {
   public:
    auto moduleConnected() -> bool override { return lcrApp_LcrCheckExtensionModuleConnection(true) == RP_OK; }
    auto init() -> int override {
        const int ret = lcrApp_lcrInit();
        m_init = ret == 0;
        return ret;
    }
    auto setDcCoupling() -> void override {
        rp_AcqSetAC_DC(RP_CH_1, RP_DC);
        rp_AcqSetAC_DC(RP_CH_2, RP_DC);
    }
    auto setShunt(int index) -> int override {
        lcrApp_LcrSetShuntIsAuto(false);
        if (index < 0) {
            return lcrApp_LcrSetShuntIsAuto(true);
        }
        return lcrApp_LcrSetShunt(static_cast<lcr_shunt_t>(index));
    }
    auto start(unsigned freqHz) -> int override {
        int ret = lcrApp_LcrSetFrequency(static_cast<float>(freqHz));
        if (ret == 0) {
            ret = lcrApp_GenRun();
        }
        if (ret == 0) {
            ret = lcrApp_LcrRun();
        }
        return ret;
    }
    auto shunt() -> int override {
        lcr_shunt_t s = RP_LCR_S_NOT_INIT;
        lcrApp_LcrGetShunt(&s);
        return static_cast<int>(s);
    }
    auto read(LcrData* d) -> int override {
        lcr_main_data_t m{};
        const int ret = lcrApp_LcrCopyParams(&m);
        d->z = m.lcr_amplitude;
        d->phase = m.lcr_phase;
        d->ls = m.lcr_L_s;
        d->cs = m.lcr_C_s;
        d->rs = m.lcr_R_s;
        d->lp = m.lcr_L_p;
        d->cp = m.lcr_C_p;
        d->rp = m.lcr_R_p;
        d->q = m.lcr_Q_s;
        d->d = m.lcr_D_s;
        d->xs = m.lcr_X_s;
        d->gp = m.lcr_G_p;
        d->bp = m.lcr_B_p;
        d->yAbs = m.lcr_Y_abs;
        d->phaseY = m.lcr_Phase_Y;
        return ret;
    }
    auto release() -> void override {
        if (m_init) {
            lcrApp_LcrRelease();
            m_init = false;
        }
    }

   private:
    bool m_init = false;
};

}  // namespace

auto boardHw() -> LcrHw& {
    static BoardLcrHw hw;
    return hw;
}

}  // namespace lcrtool
