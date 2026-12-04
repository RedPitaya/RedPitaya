/**
 * @brief Stimulus -> response analysis (see measure.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "measure.h"

#include <algorithm>
#include <cmath>

namespace rp::scope {

namespace {

constexpr double kPi = 3.141592653589793;

}  // namespace

auto wrapDeg(double deg) -> double {
    double d = std::fmod(deg, 360.0);
    if (d <= -180.0) {
        d += 360.0;
    } else if (d > 180.0) {
        d -= 360.0;
    }
    return d;
}

auto wholePeriods(uint64_t samples, double rate, double freq) -> uint64_t {
    if (rate <= 0 || freq <= 0) {
        return 0;
    }
    return static_cast<uint64_t>(std::floor(static_cast<double>(samples) * freq / rate + 1e-9));
}

auto toneAt(const int16_t* counts, size_t n, size_t from, double scale, double rate, double freq) -> std::optional<Tone> {
    if (from >= n) {
        return std::nullopt;
    }
    const uint64_t periods = wholePeriods(n - from, rate, freq);
    if (periods == 0) {
        return std::nullopt;
    }
    // the samples of exactly `periods` periods (rounded: a fraction of a sample is left out)
    const uint64_t m = std::min<uint64_t>(n - from, static_cast<uint64_t>(std::llround(static_cast<double>(periods) * rate / freq)));
    const double w = 2 * kPi * freq / rate;
    double mean = 0;
    for (uint64_t i = 0; i < m; ++i) {
        mean += counts[from + i];
    }
    mean /= static_cast<double>(m);
    double re = 0, im = 0;
    for (uint64_t i = 0; i < m; ++i) {
        const double x = counts[from + i] - mean;
        re += x * std::cos(w * static_cast<double>(i));
        im -= x * std::sin(w * static_cast<double>(i));
    }
    Tone t;
    t.samples = m;
    t.periods = periods;
    t.amplitudeV = 2.0 * std::hypot(re, im) / static_cast<double>(m) * std::fabs(scale);
    // a negative scale turns the signal over
    t.phaseDeg = wrapDeg(std::atan2(im, re) * 180.0 / kPi + (scale < 0 ? 180.0 : 0.0));
    return t;
}

auto firstCrossing(const int16_t* counts, size_t n, size_t from, double rate) -> std::optional<double> {
    if (from >= n || rate <= 0) {
        return std::nullopt;
    }
    const auto [lo, hi] = std::minmax_element(counts + from, counts + n);
    const double range = static_cast<double>(*hi) - static_cast<double>(*lo);
    if (range <= 2) {
        return std::nullopt;  // flat: noise of a count or two
    }
    // the level at the start
    double start = counts[from];
    if (from > 0) {
        double sum = 0;
        for (size_t i = 0; i < from; ++i) {
            sum += counts[i];
        }
        start = sum / static_cast<double>(from);
    }
    // the first move: more than 10 % of the range away from it
    size_t moved = n;
    for (size_t i = from; i < n; ++i) {
        if (std::fabs(counts[i] - start) > 0.1 * range) {
            moved = i;
            break;
        }
    }
    if (moved == n) {
        return std::nullopt;
    }
    const bool up = counts[moved] > start;
    const double target = up ? static_cast<double>(*hi) : static_cast<double>(*lo);
    const double half = start + 0.5 * (target - start);
    for (size_t i = from; i < n; ++i) {
        if (up ? counts[i] >= half : counts[i] <= half) {
            if (i == from) {
                return 0.0;
            }
            const double a = counts[i - 1];
            const double b = counts[i];
            const double frac = b != a ? std::clamp((half - a) / (b - a), 0.0, 1.0) : 0.0;
            return (static_cast<double>(i - 1 - from) + frac) / rate;
        }
    }
    return std::nullopt;
}

auto phaseDelay(double phaseDeg, double referencePhaseDeg, double freq) -> double {
    // a lead of a few degrees (the phase response of the path) is a small negative delay, not a lag of
    // nearly a period
    return -wrapDeg(phaseDeg - referencePhaseDeg) / 360.0 / freq + 0.0;  // + 0.0: no -0 for the reference itself
}

}  // namespace rp::scope
