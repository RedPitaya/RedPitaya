/**
 * @brief The capture of the scope tools (rp-acquire, rp-measure): the plan, the set-up of the
 * acquisition, one shot (arm, wait, stop, read). The caller checks the image, takes the lock and
 * maps librp first (session.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_SCOPE_ACQ_CORE_H
#define RP_SCOPE_ACQ_CORE_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "bin_lib/bin_file.h"
#include "hw.h"
#include "rp-cli/board.h"
#include "rp-cli/output.h"
#include "rp-cli/units.h"

namespace rp::scope {

inline auto rpChannel(int ch) -> rp_channel_t {
    return static_cast<rp_channel_t>(ch - 1);
}

struct Trigger {
    rp_acq_trig_src_t source = RP_TRIG_SRC_NOW;
    int channel = 0;  // 1..4 of an input, 0 now, -1 external, -2 the generator
    auto hasLevel() const -> bool { return channel != 0 && channel != -2; }
};

// "now", "ch1_pe", ..., "ext_ae", "awg_pe", ... -> the source of librp and its input
auto triggerOf(const std::string& name) -> Trigger;
// The name of a source of librp ("disabled", "now", "ch1_pe", ...)
auto triggerName(rp_acq_trig_src_t source) -> std::string;

struct Channel {
    int ch = 1;
    // split trigger: its own source, level, wait, trigger point and time
    std::string trigName;
    Trigger trig;
    double level = 0;
    double waited = 0;
    uint32_t pos = 0;
    std::optional<uint64_t> triggerNs;
    bool hv = false;
    std::optional<bool> dc;  // null: no AC/DC on the model
    double scale = 0, offset = 0;
    std::vector<int16_t> counts;
};

// Everything the options say, checked before the board is touched.
struct Plan {
    uint64_t n = 0;
    uint64_t dec = 1;
    uint64_t pre = 0;
    uint32_t bufferSamples = 0;  // --axi: n rounded up to 8 (librp takes multiples of 8)
    bool axi = false, bits16 = false, calibration = true, split = false, averaging = true, interrupts = false;
    std::string trigName;
    Trigger trig;
    double level = 0;
    std::vector<Channel> chans;
    std::vector<bool> hv, dc;  // of every input of the model
    int bits = 14;
    double rate = 0;
    rp::cli::Duration timeout;
    // the set-up besides the capture
    bool bypass = false, equalization = false, shaping = false;
    std::optional<double> debounceS, hysteresis;
    std::optional<std::string> triggerOut;  // "adc" or "off"
};

// The scale of the calibrated counts of librp: volts = counts * scale + offset.
auto scaleOf(Hw& api, int ch, int bits) -> std::pair<double, double>;

// The acquisition for the plan: everything up to arming the trigger; the cleanup stops it again
// (and disarms the trigger, turns the split mode and the AXI buffers off).
auto setupCapture(Plan& p, const rp::cli::board::Context& ctx, rp::cli::Output& out, Hw& api, const std::function<void(const char*)>& step) -> void;

struct Shot {
    double waited = 0;
    std::optional<uint64_t> triggerNs;  // the FPGA clock at the trigger (common trigger)
};
// One capture into p.chans[].counts: arm, `armed()` (if given) once the trigger is armed, wait for
// the trigger and the end (E_TIMEOUT after p.timeout), stop, read. `first`: the scale of every input
// is read (and checked against the volts of librp) too.
auto shoot(Plan& p, Hw& api, rp::cli::Output& out, bool first, const std::function<void()>& armed = {}) -> Shot;

// The header of a BIN v1 file of the captured inputs (their scale to volts in the channel table).
auto binInfo(const Plan& p, const rp::cli::board::BoardFacts& facts) -> bin_lib::FileInfo;

// Debug lines of the timing ("12.3 ms  the calibration read") with --verbose.
auto stepper(rp::cli::Output& out) -> std::function<void(const char*)>;

}  // namespace rp::scope

#endif  // RP_SCOPE_ACQ_CORE_H
