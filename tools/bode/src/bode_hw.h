/**
 * @brief The board as the named form of bode sees it: the Bode analyzer of librpapp (bodeApp.h),
 * one call per step of the old tool, so a sweep measures exactly as the old one does.
 *
 * On the board boardHw() calls librpapp and librp; the unit tests on the build host give a fake.
 * No librp header here: the tests build without it.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef BODE_HW_H
#define BODE_HW_H

#include <string>

namespace bodetool {

class BodeHw {
   public:
    virtual ~BodeHw() = default;

    // The calibration of the Bode analyzer (/tmp/ba_calib.data): read it (false: there is none),
    // remove it, append one point of the raw response (0 = written).
    virtual auto readCalibration() -> bool = 0;
    virtual auto resetCalibration() -> void = 0;
    virtual auto writeCalibration(float freq, float gainDb, float phaseDeg) -> int = 0;
    // The correction of the calibration at `freq` (none read: the value unchanged).
    virtual auto calibGain(float freq, float gainDb) -> float = 0;
    virtual auto calibPhase(float freq, float phaseDeg) -> float = 0;

    // rp_Init, rpApp_BaInit (the generator reset), rpApp_BaSafeThreadAcqPrepare: a librp code.
    virtual auto init() -> int = 0;
    // rp_Release, rpApp_BaRelease.
    virtual auto release() -> void = 0;

    // One measurement (rpApp_BaGetAmplPhase, RP_BA_LOGIC_TRAP): a sine of `amplitude` (peak, V) on
    // `offset` at `freq` on output 1, IN1 the input and IN2 the output of the device; the output is
    // off afterwards. false: the gain is not a number (RP_EOOR, no signal on an input).
    virtual auto measure(float amplitude, float offset, int periods, float freq, float probe, float* gainDb, float* phaseDeg) -> bool = 0;

    // Output 1 at 0 V and off (a disabled output keeps its offset otherwise).
    virtual auto outputOff() -> void = 0;

    // The root of the files besides librp (the FPGA owner, the locks): "/" on the board.
    virtual auto root() const -> std::string { return "/"; }
};

// The board (librpapp, librp).
auto boardHw() -> BodeHw&;

}  // namespace bodetool

#endif  // BODE_HW_H
