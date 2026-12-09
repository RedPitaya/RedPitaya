/**
 * @brief A fake of the LED functions of rp_hw, of hw-profiles' E3 getter and of the E3 module
 * probe, for the unit tests of led_control on the build host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LED_CONTROL_FAKE_HW_H
#define LED_CONTROL_FAKE_HW_H

#include <set>
#include <string>
#include <vector>

namespace fakehw {

struct State {
    bool mmc = true;
    bool hb = true;
    bool eth = true;
    bool e3Present = false;           // rp_HPGetIsE3PresentOrDefault
    bool e3Module = false;            // checkExtensionModuleConnection
    std::set<std::string> failing;    // names of functions that return RP_HW_EUF
    std::vector<std::string> calls;   // the setters called: "rp_SetLEDMMCState(0)"
    std::string logFile;              // the calls are also appended here (a child process of the test)
};

auto state() -> State&;
auto reset() -> void;
// The calls appended to state().logFile, one per line.
auto loggedCalls() -> std::vector<std::string>;

}  // namespace fakehw

#endif  // LED_CONTROL_FAKE_HW_H
