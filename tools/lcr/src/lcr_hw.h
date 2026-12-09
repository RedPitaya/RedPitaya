/**
 * @brief The board as the named form of lcr sees it: the LCR meter of librpapp_lcr (lcrApp.h), the
 * calls of the old tool. On the board boardHw(); the unit tests on the build host give a fake. No
 * librp header here: the tests build without it.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LCR_HW_H
#define LCR_HW_H

#include <string>

namespace lcrtool {

// lcr_main_data_t of lcrApp.h, the values the tool shows.
struct LcrData {
    double z = 0;       // |Z|, Ohm (lcr_amplitude)
    double phase = 0;   // deg
    double ls = 0, cs = 0, rs = 0;  // series: H, F, Ohm
    double lp = 0, cp = 0, rp = 0;  // parallel
    double q = 0, d = 0;
    double xs = 0;      // series reactance, Ohm
    double gp = 0, bp = 0, yAbs = 0;  // S
    double phaseY = 0;  // deg
};

class LcrHw {
   public:
    virtual ~LcrHw() = default;

    // The LCR extension module answers on the I2C bus (lcrApp_LcrCheckExtensionModuleConnection):
    // the expander at 0x20 on /dev/i2c-0. Needs no librp.
    virtual auto moduleConnected() -> bool = 0;
    // lcrApp_lcrInit (rp_Init, the defaults of the LCR meter): an lcr/librp code, 0 = OK.
    virtual auto init() -> int = 0;
    // The inputs DC coupled (models with AC/DC coupling, as the old tool).
    virtual auto setDcCoupling() -> void = 0;
    // The shunt: index 0..5 (10 Ohm .. 1 MOhm) or -1 for the automatic ranging; 0 = OK.
    virtual auto setShunt(int index) -> int = 0;
    // The frequency, then the generator and the measurement thread; 0 = OK.
    virtual auto start(unsigned freqHz) -> int = 0;
    // The shunt in use (index 0..5, -1 not set).
    virtual auto shunt() -> int = 0;
    // The last measurement (lcrApp_LcrCopyParams); 0 = OK.
    virtual auto read(LcrData* data) -> int = 0;
    // lcrApp_LcrRelease: the thread stopped, both outputs off, librp released.
    virtual auto release() -> void = 0;

    // The root of the files besides librp (the FPGA owner, the locks, the correction files of the
    // LCR application): "/" on the board.
    virtual auto root() const -> std::string { return "/"; }
};

// The board (librpapp_lcr, librp).
auto boardHw() -> LcrHw&;

}  // namespace lcrtool

#endif  // LCR_HW_H
