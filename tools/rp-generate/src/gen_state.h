/**
 * @brief What rp-generate set on a channel: /run/redpitaya/rp-generate/ch<N>, one "key=value" per line.
 *
 * librp cannot read the waveform, the amplitude and most other settings back from the FPGA (its
 * getters give the memory of their own process), so generate keeps what it set; --status compares
 * it with what the registers say (the output on, the trigger source). /run is a tmpfs: after a
 * reboot nothing is known. No librp here.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef GEN_STATE_H
#define GEN_STATE_H

#include <cstdint>
#include <optional>
#include <string>

namespace gentool {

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

}  // namespace gentool

#endif  // GEN_STATE_H
