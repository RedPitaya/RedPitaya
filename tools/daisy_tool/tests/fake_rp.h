/**
 * @brief A fake of the librp calls of daisy_tool: the registers are fields, the calls are logged.
 */

#ifndef DAISY_TOOL_FAKE_RP_H
#define DAISY_TOOL_FAKE_RP_H

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace fakerp {

struct State {
    bool trigSync = false;
    bool clockTx = false;  // the two enable bits of the clock sync
    bool clockRx = false;
    uint32_t extReserved = 0;  // reserved bits of the external trigger register
    bool clockSupported = true;  // false: the clock calls give RP_NOTS, as librp on a model without it
    bool trigOut = false;
    int source = 0;  // OUT_TR_ADC
    double adcUs = 0.5;
    double dacUs = 500;
    bool inited = false;
    std::set<std::string> failing;   // calls that return an error
    std::vector<std::string> calls;  // the setters, in order
    std::string logFile;             // the setters are also appended here (child processes)
};

auto state() -> State&;
auto reset() -> void;
auto loggedCalls() -> std::vector<std::string>;

}  // namespace fakerp

#endif
