// The option table of rp-measure and the analysis (DFT at one frequency, the first crossing).

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

#include "facts.h"
#include "meas_spec.h"
#include "measure.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/testing.h"

namespace board = rp::cli::board;
using rp::scope::firstCrossing;
using rp::scope::toneAt;

namespace {

constexpr double kPi = 3.141592653589793;

// A cos(2 pi f k / rate + phase) in counts, `idle` samples of 0 before it
auto cosine(double a, double f, double rate, double phaseDeg, size_t n, size_t idle = 0) -> std::vector<int16_t> {
    std::vector<int16_t> v(n, 0);
    for (size_t k = idle; k < n; ++k) {
        v[k] = static_cast<int16_t>(std::lround(a * std::cos(2 * kPi * f * static_cast<double>(k - idle) / rate + phaseDeg * kPi / 180)));
    }
    return v;
}

}  // namespace

TEST(MeasureSpec, EveryModelTableIsValid) {
    for (const auto& f : {facts125(), facts250(), facts4in()}) {
        const auto m = meastool::makeMeasure(board::Context::fromFacts(f));
        EXPECT_TRUE(m.spec.validate().empty()) << f.modelName << ": " << m.spec.validate().front();
        const auto lint = rp::cli::lintNames(m.spec);
        EXPECT_TRUE(lint.empty()) << f.modelName << ": " << lint.front();
        const auto ex = rp::cli::checkExamples(m.spec);
        EXPECT_TRUE(ex.empty()) << f.modelName << ": " << ex.front();
        EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(m.spec)).empty()) << f.modelName;
    }
}

TEST(MeasureAnalysis, ToneOfACosine) {
    const double rate = 125e6 / 64;
    const auto v = cosine(4096, 10e3, rate, 30, 16384);
    const auto t = toneAt(v.data(), v.size(), 0, 1.0 / 8192, rate, 10e3);
    ASSERT_TRUE(t);
    EXPECT_NEAR(t->amplitudeV, 0.5, 1e-3);
    EXPECT_NEAR(t->phaseDeg, 30, 0.05);
    EXPECT_EQ(t->periods, 83u) << "16384 samples at 1.953 MHz hold 83 whole periods of 10 kHz";
    // a sine from its zero: cos(wt - 90)
    const auto s = cosine(4096, 10e3, rate, -90, 16384);
    EXPECT_NEAR(toneAt(s.data(), s.size(), 0, 1.0 / 8192, rate, 10e3)->phaseDeg, -90, 0.05);
    // a negative scale turns it over
    EXPECT_NEAR(toneAt(v.data(), v.size(), 0, -1.0 / 8192, rate, 10e3)->phaseDeg, -150, 0.05);
    EXPECT_FALSE(toneAt(v.data(), 100, 0, 1.0 / 8192, rate, 10e3)) << "less than one period";
}

TEST(MeasureAnalysis, ToneFromTheStart) {
    // 500 samples of nothing, then the cosine: the phase is against sample 500
    const double rate = 1e6;
    const auto v = cosine(2000, 1e3, rate, 45, 16384, 500);
    const auto t = toneAt(v.data(), v.size(), 500, 1.0 / 8192, rate, 1e3);
    ASSERT_TRUE(t);
    EXPECT_NEAR(t->phaseDeg, 45, 0.05);
    EXPECT_NEAR(t->amplitudeV, 2000.0 / 8192, 1e-4);
}

TEST(MeasureAnalysis, FirstCrossing) {
    const double rate = 1e6;
    // a step from 30 counts (not the middle) up to 1000 at sample 50: the middle of its edge
    std::vector<int16_t> step(1000, 30);
    step[50] = 500;
    for (size_t k = 51; k < step.size(); ++k) {
        step[k] = 1000;
    }
    EXPECT_NEAR(*firstCrossing(step.data(), step.size(), 0, rate), 50.03e-6, 1e-9) << "(30 + 1000) / 2 = 515 between 500 and 1000";
    // with 20 samples before the start: their level is the start level
    EXPECT_NEAR(*firstCrossing(step.data(), step.size(), 20, rate), 30e-6, 1e-7);
    // down from high
    std::vector<int16_t> down(1000, 800);
    for (size_t k = 100; k < down.size(); ++k) {
        down[k] = -800;
    }
    EXPECT_NEAR(*firstCrossing(down.data(), down.size(), 0, rate), 99.5e-6, 1e-9);
    // flat: no move
    std::vector<int16_t> flat(1000, 7);
    EXPECT_FALSE(firstCrossing(flat.data(), flat.size(), 0, rate));
}

TEST(MeasureAnalysis, PhaseDelay) {
    EXPECT_NEAR(rp::scope::phaseDelay(-18, 0, 100e3), 0.5e-6, 1e-12);
    EXPECT_NEAR(rp::scope::phaseDelay(-108, -90, 100e3), 0.5e-6, 1e-12);
    EXPECT_FALSE(std::signbit(rp::scope::phaseDelay(30, 30, 1e6))) << "the reference itself: 0, not -0";
    EXPECT_NEAR(rp::scope::phaseDelay(-179, 0, 1e6), 179.0 / 360 * 1e-6, 1e-12) << "up to half a period";
    EXPECT_NEAR(rp::scope::phaseDelay(179, 0, 1e6), -179.0 / 360 * 1e-6, 1e-12) << "beyond half a period: a lead";
    EXPECT_NEAR(rp::scope::phaseDelay(0.36, 0, 10e3), -0.1e-6, 1e-12) << "a small lead is a small negative delay";
}

TEST(MeasureAnalysis, Wrap) {
    EXPECT_DOUBLE_EQ(rp::scope::wrapDeg(190), -170);
    EXPECT_DOUBLE_EQ(rp::scope::wrapDeg(-180), 180);
    EXPECT_DOUBLE_EQ(rp::scope::wrapDeg(540), 180);
    EXPECT_EQ(rp::scope::wholePeriods(16384, 125e6 / 64, 10e3), 83u);
}
