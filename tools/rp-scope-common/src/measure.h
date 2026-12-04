/**
 * @brief Stimulus -> response: the tone of a signal at the stimulus frequency and the delay of its
 * first crossing (rp-measure). Pure functions, tested on the build host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_SCOPE_MEASURE_H
#define RP_SCOPE_MEASURE_H

#include <cstddef>
#include <cstdint>
#include <optional>

namespace rp::scope {

// x(t) ~ amplitude * cos(2 pi f t + phase) + ...: the peak amplitude in volts and the phase in
// degrees (-180, 180] of the frequency f, t = 0 at sample `from`.
struct Tone {
    double amplitudeV = 0;
    double phaseDeg = 0;
    uint64_t samples = 0;  // the window: whole periods of f from `from`
    uint64_t periods = 0;
};

// The DFT at one frequency over the most whole periods of `freq` in counts[from, n) (volts =
// counts * scale + offset; the offset does not change the tone). nullopt with less than one period.
auto toneAt(const int16_t* counts, size_t n, size_t from, double scale, double rate, double freq) -> std::optional<Tone>;

// The whole periods of `freq` that `samples` samples at `rate` hold.
auto wholePeriods(uint64_t samples, double rate, double freq) -> uint64_t;

// The time from sample `from` to the 50 % point of the first move of the signal: from its level at
// the start (the mean of the samples before `from`, else sample `from`) half the way to the far end
// of its range in the direction it moves first (the first sample more than 10 % of the range away
// from that level), interpolated between two samples. A step gives the middle of its edge.
// nullopt if it does not move (or is flat).
auto firstCrossing(const int16_t* counts, size_t n, size_t from, double rate) -> std::optional<double>;

// The delay of a tone against the reference tone at frequency f: the phase it lags, as a time in
// [-half a period, half a period); a lead is negative.
auto phaseDelay(double phaseDeg, double referencePhaseDeg, double freq) -> double;

// An angle in degrees into (-180, 180].
auto wrapDeg(double deg) -> double;

}  // namespace rp::scope

#endif  // RP_SCOPE_MEASURE_H
