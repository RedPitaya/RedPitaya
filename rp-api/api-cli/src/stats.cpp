/**
 * @brief The summary of a capture: levels, frequency, duty, edges, clipping, preview.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/stats.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>

#include "rp-cli/json.h"

namespace rp::cli::stats {

auto Signal::volts(const float* data, size_t n, double rateHz) -> Signal {
    Signal s;
    s.data = data;
    s.samples = n;
    s.type = SampleType::Float32;
    s.rateHz = rateHz;
    return s;
}

auto Signal::counts(const int16_t* data, size_t n, double rateHz, double voltsPerCount, double offsetV, int bits) -> Signal {
    Signal s;
    s.data = data;
    s.samples = n;
    s.type = SampleType::Int16;
    s.rateHz = rateHz;
    s.scale = voltsPerCount;
    s.offset = offsetV;
    if (bits > 1 && bits <= 16) {
        s.clipLow = -std::ldexp(1.0, bits - 1);
        s.clipHigh = std::ldexp(1.0, bits - 1) - 1;
    }
    return s;
}

namespace {

template <typename T>
auto toSample(double v) -> T {
    if constexpr (std::is_integral_v<T>) {
        return static_cast<T>(std::clamp(v, static_cast<double>(std::numeric_limits<T>::lowest()), static_cast<double>(std::numeric_limits<T>::max())));
    } else {
        return static_cast<T>(v);
    }
}

// In sample units until the end: the scale is applied to the results only.
template <typename T>
auto summarizeT(const T* x, const Signal& sig, const Options& opt) -> Summary {
    Summary r;
    const size_t n = sig.samples;
    r.samples = n;
    if (n == 0) {
        return r;
    }
    const double k = sig.scale;
    const double b = sig.offset;
    const auto toV = [&](double raw) { return raw * k + b; };

    // ---- pass 1: levels, moments, clipping, preview; bin by bin, in the type of the samples.
    // Integer samples: exact int64 sums (no conversion per sample); float samples: double sums of
    // the samples shifted by the first one (no loss of precision on a large DC part).
    using Acc = std::conditional_t<std::is_integral_v<T>, int64_t, double>;
    const Acc shift = static_cast<Acc>(x[0]);
    Acc s1 = 0, s2 = 0;
    T lo = x[0], hi = x[0];
    uint64_t clipped = 0;
    const bool clipCheck = sig.clipLow || sig.clipHigh;
    // the clip limits in the sample type: v <= lo <=> v <= floor(lo), v >= hi <=> v >= ceil(hi)
    const double tMin = static_cast<double>(std::numeric_limits<T>::lowest());
    const double tMax = static_cast<double>(std::numeric_limits<T>::max());
    const bool lowClip = sig.clipLow && *sig.clipLow >= tMin;
    const bool highClip = sig.clipHigh && *sig.clipHigh <= tMax;
    const T clipLoT = lowClip ? toSample<T>(std::floor(*sig.clipLow)) : T{};
    const T clipHiT = highClip ? toSample<T>(std::ceil(*sig.clipHigh)) : T{};
    const size_t bins = std::min(opt.previewBins, n);
    r.previewMinV.assign(bins, 0);
    r.previewMaxV.assign(bins, 0);
    const size_t ranges = std::max<size_t>(bins, 1);
    for (size_t bin = 0; bin < ranges; ++bin) {
        // bin b holds the samples [b*n/B, (b+1)*n/B)
        const size_t from = static_cast<size_t>(static_cast<unsigned long long>(bin) * n / ranges);
        const size_t to = static_cast<size_t>(static_cast<unsigned long long>(bin + 1) * n / ranges);
        T bLo = x[from], bHi = x[from];
        Acc b1 = 0, b2 = 0;
        for (size_t i = from; i < to; ++i) {
            const T v = x[i];
            bLo = v < bLo ? v : bLo;
            bHi = v > bHi ? v : bHi;
            const Acc d = static_cast<Acc>(v) - shift;
            b1 += d;
            b2 += d * d;
        }
        if (clipCheck) {
            for (size_t i = from; i < to; ++i) {
                clipped += ((lowClip && x[i] <= clipLoT) || (highClip && x[i] >= clipHiT)) ? 1 : 0;
            }
        }
        s1 += b1;
        s2 += b2;
        lo = bLo < lo ? bLo : lo;
        hi = bHi > hi ? bHi : hi;
        if (bins > 0) {
            r.previewMinV[bin] = static_cast<float>(toV(k >= 0 ? bLo : bHi));
            r.previewMaxV[bin] = static_cast<float>(toV(k >= 0 ? bHi : bLo));
        }
    }
    if (bins > 0 && sig.rateHz > 0) {
        r.previewBinS = static_cast<double>(n) / static_cast<double>(bins) / sig.rateHz;
    }
    const double nn = static_cast<double>(n);
    const double d1 = static_cast<double>(s1);
    const double mean = static_cast<double>(shift) + d1 / nn;
    const double m2 = std::max(0.0, static_cast<double>(s2) - d1 * d1 / nn);
    const double absK = std::fabs(k);
    r.minV = toV(k >= 0 ? lo : hi);
    r.maxV = toV(k >= 0 ? hi : lo);
    r.meanV = toV(mean);
    r.peakToPeakV = (static_cast<double>(hi) - static_cast<double>(lo)) * absK;
    r.acRmsV = std::sqrt(m2 / static_cast<double>(n)) * absK;
    // RMS of the volts (with the offset of the scale): mean^2 + variance
    r.rmsV = std::sqrt(r.meanV * r.meanV + r.acRmsV * r.acRmsV);
    r.clippedSamples = clipped;

    const double dlo = static_cast<double>(lo), dhi = static_cast<double>(hi);
    // ---- pass 2: crossings with hysteresis (in sample units; a negative scale swaps up and down)
    const double level = opt.levelV && k != 0 ? (*opt.levelV - b) / k : (dlo + dhi) / 2;
    const double hyst = opt.hysteresisFraction * (dhi - dlo);
    r.levelV = toV(level);
    r.hysteresisV = hyst * absK;
    if (dhi - dlo <= 0) {
        return r;
    }
    // the band stays inside the signal: a level given near a peak still sees every period
    const double up = std::min(level + hyst / 2, (level + dhi) / 2);
    const double down = std::max(level - hyst / 2, (level + dlo) / 2);
    const bool invert = k < 0;  // rising in volts is falling in counts
    // the band in the sample type: for integers v >= up <=> v >= ceil(up), v <= down <=> v <= floor(down)
    const T upT = toSample<T>(std::is_integral_v<T> ? std::ceil(up) : up);
    const T downT = toSample<T>(std::is_integral_v<T> ? std::floor(down) : down);
    enum class State { Unknown, Low, High } state = State::Unknown;
    std::vector<double> rises, falls;  // interpolated moments, in samples
    const auto at = [&](size_t i0) {     // the crossing of `level` between i0 and i0 + 1
        const double a = x[i0], c = x[i0 + 1];
        return c == a ? static_cast<double>(i0) : static_cast<double>(i0) + (level - a) / (c - a);
    };
    // Only the state machine runs per sample; at a confirmed crossing the moment it passed the level
    // is found by walking back to the last sample on the other side.
    for (size_t i = 0; i < n; ++i) {
        const T v = x[i];
        if (state != State::High) {
            if (v >= upT) {
                if (state == State::Low) {
                    size_t j = i;
                    while (j > 0 && static_cast<double>(x[j - 1]) >= level) {
                        --j;
                    }
                    if (j > 0) {
                        rises.push_back(at(j - 1));
                    }
                }
                state = State::High;
            } else if (state == State::Unknown && v <= downT) {
                state = State::Low;
            }
        } else if (v <= downT) {
            size_t j = i;
            while (j > 0 && static_cast<double>(x[j - 1]) < level) {
                --j;
            }
            if (j > 0) {
                falls.push_back(at(j - 1));
            }
            state = State::Low;
        }
    }
    if (invert) {
        std::swap(rises, falls);
    }
    r.risingEdges = rises.size();
    r.fallingEdges = falls.size();
    if (rises.size() >= 2 && sig.rateHz > 0) {
        const double span = rises.back() - rises.front();
        r.periods = rises.size() - 1;
        r.frequencyHz = static_cast<double>(r.periods) * sig.rateHz / span;
        if (rises.size() >= 3) {
            const double meanP = span / static_cast<double>(r.periods);
            double acc = 0;
            for (size_t i = 1; i < rises.size(); ++i) {
                const double d = rises[i] - rises[i - 1] - meanP;
                acc += d * d;
            }
            r.periodJitterS = std::sqrt(acc / static_cast<double>(r.periods)) / sig.rateHz;
        }
        // the time above the level in the whole periods: from each rise to the next fall
        double high = 0;
        size_t f = 0;
        for (size_t i = 0; i + 1 < rises.size(); ++i) {
            while (f < falls.size() && falls[f] <= rises[i]) {
                ++f;
            }
            const double end = f < falls.size() && falls[f] < rises[i + 1] ? falls[f] : rises[i + 1];
            high += end - rises[i];
        }
        r.dutyPct = 100.0 * high / span;
    }
    return r;
}

template <typename W>
auto edgesT(const W* w, size_t n, unsigned bit, size_t maxPositions) -> BitEdges {
    BitEdges e;
    if (n == 0) {
        return e;
    }
    const W mask = static_cast<W>(W(1) << bit);
    bool prev = (w[0] & mask) != 0;
    e.first = prev;
    for (size_t i = 1; i < n; ++i) {
        const bool cur = (w[i] & mask) != 0;
        if (cur != prev) {
            (cur ? e.rising : e.falling)++;
            if (e.positions.size() < maxPositions) {
                e.positions.push_back(i);
            }
            prev = cur;
        }
    }
    e.last = prev;
    return e;
}

}  // namespace

auto summarize(const Signal& signal, const Options& options) -> Summary {
    if (signal.data == nullptr || signal.samples == 0) {
        Summary r;
        return r;
    }
    switch (signal.type) {
        case SampleType::Float32:
            return summarizeT(static_cast<const float*>(signal.data), signal, options);
        case SampleType::Int16:
            return summarizeT(static_cast<const int16_t*>(signal.data), signal, options);
        case SampleType::Int8:
            return summarizeT(static_cast<const int8_t*>(signal.data), signal, options);
    }
    return {};
}

auto edgesOfBit(const uint8_t* words, size_t n, unsigned bit, size_t maxPositions) -> BitEdges {
    return edgesT(words, n, bit % 8, maxPositions);
}

auto edgesOfBit(const uint16_t* words, size_t n, unsigned bit, size_t maxPositions) -> BitEdges {
    return edgesT(words, n, bit % 16, maxPositions);
}

auto edgesOfBit(const uint32_t* words, size_t n, unsigned bit, size_t maxPositions) -> BitEdges {
    return edgesT(words, n, bit % 32, maxPositions);
}

auto declareFields(ToolSpec& spec, const std::string& prefix, const std::string& action) -> Fields {
    const auto f = [&](const std::string& name, FieldType type, const char* help) {
        auto d = spec.field(prefix + "." + name, type, help);
        if (!action.empty()) {
            d.action(action);
        }
        return d;
    };
    Fields x;
    x.array = prefix.substr(0, prefix.find("[]"));
    x.samples = f("samples", FieldType::UInt, "Samples of the capture").unit("samples");
    x.minV = f("min_v", FieldType::Float, "Minimum").unit("V");
    x.maxV = f("max_v", FieldType::Float, "Maximum").unit("V");
    x.meanV = f("mean_v", FieldType::Float, "Mean (the DC part)").unit("V");
    x.rmsV = f("rms_v", FieldType::Float, "RMS with the DC part").unit("V");
    x.acRmsV = f("ac_rms_v", FieldType::Float, "RMS without the DC part (standard deviation)").unit("V");
    x.peakToPeakV = f("peak_to_peak_v", FieldType::Float, "Maximum - minimum").unit("V");
    x.clippedSamples = f("clipped_samples", FieldType::UInt, "Samples at the end of the input range: the input is overloaded").unit("samples");
    x.levelV = f("level_v", FieldType::Float, "The level of the crossings (the middle of min..max unless given)").unit("V");
    x.hysteresisV = f("hysteresis_v", FieldType::Float, "Hysteresis of the crossings (10 % of peak-to-peak)").unit("V");
    x.risingEdges = f("rising_edges", FieldType::UInt, "Rising crossings of the level");
    x.fallingEdges = f("falling_edges", FieldType::UInt, "Falling crossings of the level");
    x.frequencyHz = f("frequency_hz", FieldType::Float, "From the whole periods between the rising crossings; null under two crossings").unit("Hz").nullable();
    x.periods = f("periods", FieldType::UInt, "Whole periods of the frequency estimate");
    x.periodJitterS = f("period_jitter_s", FieldType::Float, "Standard deviation of the periods: small for a signal, large for noise; null under three crossings")
                          .unit("s")
                          .nullable();
    x.dutyPct = f("duty_pct", FieldType::Float, "The time above the level over the whole periods; null under two crossings").unit("%").nullable();
    x.previewMinV = f("preview.min_v[]", FieldType::Float, "Preview: the minimum of each of up to 200 equal bins of the capture").unit("V");
    x.previewMaxV = f("preview.max_v[]", FieldType::Float, "Preview: the maximum of each bin").unit("V");
    x.previewBinS = f("preview.bin_s", FieldType::Float, "The length of a preview bin; null if the rate is not known").unit("s").nullable();
    return x;
}

auto write(Output& out, const Fields& x, const std::vector<size_t>& i, const Summary& s) -> void {
    const auto opt = [](const std::optional<double>& v) { return v ? Json(*v) : Json(); };
    out.set(x.samples, i, s.samples);
    out.set(x.minV, i, s.minV);
    out.set(x.maxV, i, s.maxV);
    out.set(x.meanV, i, s.meanV);
    out.set(x.rmsV, i, s.rmsV);
    out.set(x.acRmsV, i, s.acRmsV);
    out.set(x.peakToPeakV, i, s.peakToPeakV);
    out.set(x.clippedSamples, i, s.clippedSamples);
    out.set(x.levelV, i, s.levelV);
    out.set(x.hysteresisV, i, s.hysteresisV);
    out.set(x.risingEdges, i, s.risingEdges);
    out.set(x.fallingEdges, i, s.fallingEdges);
    out.set(x.frequencyHz, i, opt(s.frequencyHz));
    out.set(x.periods, i, s.periods);
    out.set(x.periodJitterS, i, opt(s.periodJitterS));
    out.set(x.dutyPct, i, opt(s.dutyPct));
    if (s.previewMinV.empty() && out.isJson() && i.size() == 1) {
        // no samples: the arrays are there, empty (a top-level array; the nested ones have samples)
        Json& el = out.result()[x.array].element(i[0])["preview"];
        el["min_v"] = Json::array();
        el["max_v"] = Json::array();
    }
    for (size_t b = 0; b < s.previewMinV.size(); ++b) {
        std::vector<size_t> at = i;
        at.push_back(b);
        out.set(x.previewMinV, at, floatToDouble(s.previewMinV[b]));
        out.set(x.previewMaxV, at, floatToDouble(s.previewMaxV[b]));
    }
    out.set(x.previewBinS, i, opt(s.previewBinS));
}

auto write(Output& out, const Fields& x, size_t i, const Summary& s) -> void {
    write(out, x, std::vector<size_t>{i}, s);
}

}  // namespace rp::cli::stats
