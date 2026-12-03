/**
 * @brief What rp-generate (or rp-measure) set on an output: /run/redpitaya/rp-generate/ch<N>, one
 * "key=value" per line; rp-generate --status compares it with the registers.
 *
 * librp cannot read the waveform, the amplitude and most other settings back from the FPGA (its
 * getters give the memory of their own process), so generate keeps what it set; --status compares
 * it with what the registers say (the output on, the trigger source). /run is a tmpfs: after a
 * reboot nothing is known. No librp here.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_SCOPE_GEN_STATE_H
#define RP_SCOPE_GEN_STATE_H

#include <cstdint>
#include <optional>
#include <string>

namespace rp::scope {

struct ChannelState {
    int channel = 1;
    bool enabled = false;
    // configured with --no-start: the output waits for rp-generate --start
    bool ready = false;
    std::optional<std::string> waveform, arb, arbFile, sweepMode, sweepDir, load, gain, trigger, triggerOut, setBy;
    std::optional<double> frequencyHz, sweepToHz, amplitudeVpp, offsetV, phaseDeg, dutyPct, riseTimeS, fallTimeS, burstPeriodS;
    std::optional<double> initLevelV, lastLevelV, debounceS;
    std::optional<uint64_t> burstCount, burstRepetitions;
    std::optional<bool> calibration, holdLast, tempProtection, axi;
    std::optional<int64_t> setAt;
};

// Through a temporary file and rename; false (and no exception) if /run can not be written: the
// signal is on anyway, only --status will not know it.
auto writeState(const ChannelState& state, const std::string& root = "/") -> bool;
auto readState(int channel, const std::string& root = "/") -> std::optional<ChannelState>;

}  // namespace rp::scope

// rp-generate names them so
namespace gentool {
using rp::scope::ChannelState;
using rp::scope::readState;
using rp::scope::writeState;
}  // namespace gentool

#endif  // RP_SCOPE_GEN_STATE_H
