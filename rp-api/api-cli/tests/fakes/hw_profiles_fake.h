/**
 * @brief Fake hardware-profiles library for the unit tests on the build host (rp-cli-board, profiles).
 *
 * The values describe a STEMlab 125-14 v1.1; any getter can be made to fail by its name.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_HW_PROFILES_FAKE_H
#define RP_CLI_HW_PROFILES_FAKE_H

#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace fake {

struct State {
    std::set<std::string> failing;         // names of getters that return RP_HP_EU, e.g. "rp_HPGetFastADCBits"
    int modelError = 0;                    // nonzero: rp_HPGetModel fails with this code
    std::map<std::string, uint32_t> user;  // user-defined values that are set
    std::map<std::string, uint32_t> defaults{{"fast_adc_rate", 125000000},
                                             {"fast_dac_rate", 125000000},
                                             {"spec_max_rate", 125000000},
                                             {"adc_low_pass", 60000000},
                                             {"dac_low_pass", 60000000},
                                             {"gen_min_speed", 0},
                                             {"gen_max_speed", 50000000}};
    int writeError = 0;  // nonzero: rp_HPWriteUserDefinedValue/Delete fail
    int modelOverride = -1;  // rp_HPSetModelOverride: rp_HPGetModel returns it (the rest stays a 125-14)
    int overrideCalls = 0;   // set + clear calls, to see that an override is always cleared
};

auto state() -> State&;
auto reset() -> void;

}  // namespace fake

#endif  // RP_CLI_HW_PROFILES_FAKE_H
