#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <vector>

#include "rp-cli/lint.h"
#include "rp-cli/stats.h"
#include "rp-cli/testing.h"

namespace stats = rp::cli::stats;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRate = 125e6 / 8;  // 15.625 MS/s
constexpr size_t kN = 16384;

// Reference signals: the sample i at the time i / kRate.
auto sine(double freq, double amp, double dc = 0, double noise = 0, double phase = 0.3, size_t n = kN) -> std::vector<float> {
    std::mt19937 rng(42);
    std::normal_distribution<double> g(0, 1);
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) {
        v[i] = static_cast<float>(dc + amp * std::sin(2 * kPi * freq * i / kRate + phase) + noise * g(rng));
    }
    return v;
}

auto square(double freq, double duty, double lo, double hi, size_t n = kN) -> std::vector<float> {
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) {
        const double ph = std::fmod(freq * (i + 0.37) / kRate, 1.0);
        v[i] = static_cast<float>(ph < duty ? hi : lo);
    }
    return v;
}

auto summarize(const std::vector<float>& v, stats::Options o = {}) -> stats::Summary {
    return stats::summarize(stats::Signal::volts(v.data(), v.size(), kRate), o);
}

}  // namespace

TEST(Stats, SineLevelsAndFrequency) {
    const double f = 10e3;  // 10.5 periods in 16384 samples
    const auto r = summarize(sine(f, 0.5, 0.1));
    EXPECT_EQ(r.samples, kN);
    EXPECT_NEAR(r.minV, -0.4, 1e-4);
    EXPECT_NEAR(r.maxV, 0.6, 1e-4);
    EXPECT_NEAR(r.peakToPeakV, 1.0, 2e-4);
    EXPECT_NEAR(r.meanV, 0.1, 0.02) << "10.5 periods: half a period moves the mean";
    EXPECT_NEAR(r.acRmsV, 0.5 / std::sqrt(2.0), 5e-3);
    EXPECT_NEAR(r.rmsV, std::sqrt(r.meanV * r.meanV + r.acRmsV * r.acRmsV), 1e-12);
    ASSERT_TRUE(r.frequencyHz);
    EXPECT_NEAR(*r.frequencyHz / f, 1.0, 1e-5);
    EXPECT_EQ(r.periods, 9u);
    EXPECT_EQ(r.risingEdges, 10u);
    EXPECT_NEAR(r.levelV, 0.1, 1e-4);
    EXPECT_NEAR(r.hysteresisV, 0.1, 1e-4);
    ASSERT_TRUE(r.dutyPct);
    EXPECT_NEAR(*r.dutyPct, 50, 0.05);
    ASSERT_TRUE(r.periodJitterS);
    EXPECT_LT(*r.periodJitterS, 1e-9) << "a clean sine: the periods are equal";
    EXPECT_EQ(r.clippedSamples, 0u);
}

TEST(Stats, NoisySineFrequency) {
    const double f = 1e3;
    std::vector<float> v = sine(f, 0.5, 0, 0.005, 0.3, 1 << 20);  // 1 % noise, 67 periods
    const auto r = summarize(v);
    ASSERT_TRUE(r.frequencyHz);
    EXPECT_NEAR(*r.frequencyHz / f, 1.0, 1e-4);
    EXPECT_EQ(r.risingEdges, r.fallingEdges + (r.risingEdges > r.fallingEdges ? 1 : 0)) << "no extra crossings from the noise";
}

TEST(Stats, SquareDuty) {
    for (const double duty : {0.1, 0.5, 0.9}) {
        const auto r = summarize(square(100e3, duty, 0, 3.3));
        ASSERT_TRUE(r.dutyPct) << duty;
        EXPECT_NEAR(*r.dutyPct, duty * 100, 0.5) << duty;
        ASSERT_TRUE(r.frequencyHz);
        EXPECT_NEAR(*r.frequencyHz / 100e3, 1.0, 1e-3) << duty;
        EXPECT_NEAR(r.rmsV, 3.3 * std::sqrt(duty), 0.03) << duty;
    }
}

TEST(Stats, DcAndTooFewPeriods) {
    const std::vector<float> dc(1000, 0.25f);
    auto r = summarize(dc);
    EXPECT_DOUBLE_EQ(r.peakToPeakV, 0);
    EXPECT_NEAR(r.rmsV, 0.25, 1e-7);
    EXPECT_FALSE(r.frequencyHz);
    EXPECT_FALSE(r.dutyPct);
    EXPECT_EQ(r.risingEdges, 0u);
    r = summarize(sine(kRate / kN * 1.5, 1));  // 1.5 periods: one rising crossing
    EXPECT_FALSE(r.frequencyHz);
    EXPECT_FALSE(r.periodJitterS);
    r = summarize(sine(kRate / kN * 2.5, 1));  // two crossings: a frequency, no jitter
    EXPECT_TRUE(r.frequencyHz);
    EXPECT_FALSE(r.periodJitterS);
}

TEST(Stats, NoiseHasLargeJitter) {
    std::mt19937 rng(1);
    std::normal_distribution<double> g(0, 0.1);
    std::vector<float> v(kN);
    for (auto& x : v) {
        x = static_cast<float>(g(rng));
    }
    const auto noise = summarize(v);
    const auto sig = summarize(sine(100e3, 0.3, 0, 0.003));
    ASSERT_TRUE(noise.frequencyHz && noise.periodJitterS);
    ASSERT_TRUE(sig.frequencyHz && sig.periodJitterS);
    EXPECT_GT(*noise.periodJitterS * *noise.frequencyHz, 0.2) << "the periods of noise spread widely";
    EXPECT_LT(*sig.periodJitterS * *sig.frequencyHz, 0.01) << "those of a signal do not";
}

TEST(Stats, CountsWithScaleAndClipping) {
    // 14 bit counts, 1 V full scale: a sine of 1.2 V amplitude clips at both ends
    std::vector<int16_t> c(kN);
    for (size_t i = 0; i < kN; ++i) {
        const double v = 1.2 * std::sin(2 * kPi * 50e3 * i / kRate);
        c[i] = static_cast<int16_t>(std::clamp(std::lround(v * 8192), -8192L, 8191L));
    }
    const auto r = stats::summarize(stats::Signal::counts(c.data(), kN, kRate, 1.0 / 8192, 0.01, 14));
    EXPECT_GT(r.clippedSamples, kN / 5);
    EXPECT_NEAR(r.minV, -1 + 0.01, 1e-6);
    EXPECT_NEAR(r.maxV, 8191.0 / 8192 + 0.01, 1e-6);
    ASSERT_TRUE(r.frequencyHz);
    EXPECT_NEAR(*r.frequencyHz / 50e3, 1.0, 1e-4);
    // a negative scale (an inverting front end): min, max and edges stay in volts
    const auto inv = stats::summarize(stats::Signal::counts(c.data(), kN, kRate, -1.0 / 8192, 0, 14));
    EXPECT_NEAR(inv.minV, -8191.0 / 8192, 1e-6);
    EXPECT_NEAR(inv.maxV, 1.0, 1e-6);
    EXPECT_GT(inv.previewMaxV[0], inv.previewMinV[0]);
}

TEST(Stats, PreviewKeepsASpike) {
    std::vector<float> v(kN, 0.0f);
    v[12345] = 2.0f;
    v[777] = -1.0f;
    const auto r = summarize(v);
    ASSERT_EQ(r.previewMaxV.size(), 200u);
    EXPECT_FLOAT_EQ(*std::max_element(r.previewMaxV.begin(), r.previewMaxV.end()), 2.0f);
    EXPECT_FLOAT_EQ(*std::min_element(r.previewMinV.begin(), r.previewMinV.end()), -1.0f);
    EXPECT_EQ(std::max_element(r.previewMaxV.begin(), r.previewMaxV.end()) - r.previewMaxV.begin(), static_cast<long>(12345 * 200 / kN));
    ASSERT_TRUE(r.previewBinS);
    EXPECT_NEAR(*r.previewBinS, kN / 200.0 / kRate, 1e-12);
    // fewer samples than bins: one bin per sample
    const std::vector<float> few = {1, 2, 3};
    EXPECT_EQ(summarize(few).previewMinV, (std::vector<float>{1, 2, 3}));
    stats::Options o;
    o.previewBins = 0;
    EXPECT_TRUE(summarize(v, o).previewMinV.empty());
}

TEST(Stats, GivenLevel) {
    stats::Options o;
    o.levelV = 0.9;  // near the top of a 1 V sine: short time above
    const auto r = summarize(sine(10e3, 1), o);
    ASSERT_TRUE(r.dutyPct);
    EXPECT_NEAR(*r.dutyPct, 100 * std::acos(0.9) / kPi, 1.0);
    EXPECT_NEAR(r.levelV, 0.9, 1e-9);
}

TEST(Stats, EdgesOfABit) {
    const std::vector<uint16_t> w = {0x0000, 0x0004, 0x0004, 0x0000, 0x0004, 0x0001, 0x0005};
    const auto e = stats::edgesOfBit(w.data(), w.size(), 2);
    EXPECT_EQ(e.rising, 3u);
    EXPECT_EQ(e.falling, 2u);
    EXPECT_FALSE(e.first);
    EXPECT_TRUE(e.last);
    EXPECT_EQ(e.positions, (std::vector<uint64_t>{1, 3, 4, 5, 6}));
    EXPECT_EQ(stats::edgesOfBit(w.data(), w.size(), 2, 2).positions.size(), 2u);
    const std::vector<uint8_t> b = {1, 1, 1};
    EXPECT_EQ(stats::edgesOfBit(b.data(), b.size(), 0).rising, 0u);
}

TEST(Stats, FieldsInTheResult) {
    rp::cli::ToolSpec spec("acq", "Acquire");
    const auto f = stats::declareFields(spec, "channels[]");
    spec.addStandardOptions();
    EXPECT_TRUE(spec.validate().empty());
    const auto lint = rp::cli::lintNames(spec);
    EXPECT_TRUE(lint.empty()) << lint.front();
    const auto sig = sine(10e3, 0.5);
    const std::vector<float> none;
    const auto r = rp::cli::testing::runInProcess(spec, {"--json"}, [&](const rp::cli::Values&, rp::cli::Output& out) {
        stats::write(out, f, 0, summarize(sig));
        stats::write(out, f, 1, stats::summarize(stats::Signal::volts(none.data(), 0, kRate)));
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_NE(r.out.find("\"periods\":9"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"frequency_hz\":9999.99"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"frequency_hz\":null"), std::string::npos) << "an empty capture" << r.out;
    EXPECT_LT(r.out.size(), 12000u) << "a channel stays a few KB";
}
