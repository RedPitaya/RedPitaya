// The body of rp-measure against the fake board: the order of the calls (arm, then start the
// stimulus), the gain and phase of known inputs, the reference, output 2, --keep.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "facts.h"
#include "gen_state.h"
#include "hw_fake.h"
#include "meas_body.h"
#include "meas_spec.h"
#include "rp-cli/testing.h"

namespace board = rp::cli::board;
using rp::scope::FakeHw;

namespace {

constexpr double kPi = 3.141592653589793;

auto runMeas(FakeHw& hw, const std::vector<std::string>& args, const board::BoardFacts& f = facts125()) -> rp::cli::testing::RunResult {
    const auto ctx = board::Context::fromFacts(f);
    const auto m = meastool::makeMeasure(ctx);
    return rp::cli::testing::runInProcess(m.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return meastool::run(m, ctx, v, out, hw); });
}

// the number after the n-th "key": in the envelope
auto number(const std::string& out, const std::string& key, int nth = 0) -> double {
    size_t p = 0;
    for (int i = 0; i <= nth; ++i) {
        p = out.find("\"" + key + "\":", i == 0 ? 0 : p + 1);
        if (p == std::string::npos) {
            return NAN;
        }
    }
    return std::strtod(out.c_str() + p + key.size() + 3, nullptr);
}

// input 1: the 10 kHz sine of 0.5 V from its zero; input 2: half of it, 45 degrees later
auto loop(FakeHw& hw, double rate) -> void {
    hw.signal = [rate](int ch, uint32_t i) {
        const double w = 2 * kPi * 10e3 * static_cast<double>(i) / rate;
        return ch == 1 ? static_cast<int16_t>(std::lround(4096 * std::sin(w))) : static_cast<int16_t>(std::lround(2048 * std::sin(w - kPi / 4)));
    };
}

}  // namespace

TEST(MeasBody, GainAndPhaseAgainstTheGivenSine) {
    FakeHw hw;
    loop(hw, 125e6 / 64);
    const auto r = runMeas(hw, {"-c", "1", "-f", "10k", "-a", "1", "--decimation", "64", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    // armed by the trigger of the generator before the stimulus starts
    const long armed = hw.index("AcqSetTriggerSrc(8)");
    ASSERT_GE(armed, 0);
    EXPECT_LT(armed, hw.index("GenOutEnable(0)"));
    EXPECT_LT(hw.index("GenOutEnable(0)"), hw.index("GenResetTrigger(0)"));
    // the output is off afterwards, amplitude and offset 0
    EXPECT_EQ(hw.count("GenOutDisable(0)"), 3u) << "while it is set, after the capture, in the cleanup";
    EXPECT_GT(hw.index("GenAmp(0, 0)"), 0);
    EXPECT_FALSE(hw.enabled[1]);
    EXPECT_EQ(hw.calls.back(), "release()");
    // inputs[0]: gain 1, phase 0; inputs[1]: gain 0.5, phase -45
    EXPECT_NEAR(number(r.out, "gain"), 1.0, 2e-3) << r.out.substr(0, 900);
    EXPECT_NEAR(number(r.out, "phase_shift_deg"), 0, 0.1);
    EXPECT_NEAR(number(r.out, "gain", 1), 0.5, 2e-3);
    EXPECT_NEAR(number(r.out, "phase_shift_deg", 1), -45, 0.1);
    EXPECT_NEAR(number(r.out, "gain_db", 1), -6.02, 0.02);
    EXPECT_NEAR(number(r.out, "delay_s"), 0, 1e-9) << "in phase";
    EXPECT_NEAR(number(r.out, "delay_s", 1), 45.0 / 360 / 10e3, 1e-9) << "45 degrees of 10 kHz";
    EXPECT_EQ(number(r.out, "window_periods"), 83);
    const auto s = rp::scope::readState(1, hw.root());
    ASSERT_TRUE(s);
    EXPECT_FALSE(s->enabled);
    EXPECT_EQ(s->setBy.value_or("").rfind("rp-measure", 0), 0u);
}

TEST(MeasBody, ReferenceInput) {
    FakeHw hw;
    loop(hw, 125e6 / 64);
    const auto r = runMeas(hw, {"-c", "1", "-f", "10k", "-a", "0.3", "--decimation", "64", "--reference", "1", "--input", "2", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_NE(r.out.find("\"reference\":\"input 1\""), std::string::npos);
    // input 1 is measured too (it is the reference), input 2 against it
    EXPECT_NEAR(number(r.out, "gain"), 1.0, 1e-9);
    EXPECT_NEAR(number(r.out, "gain", 1), 0.5, 2e-3);
    EXPECT_NEAR(number(r.out, "phase_shift_deg", 1), -45, 0.1);
}

TEST(MeasBody, NonSineWithoutAReferenceHasNoGain) {
    FakeHw hw;
    loop(hw, 125e6 / 64);
    const auto r = runMeas(hw, {"-c", "1", "-w", "square", "-f", "10k", "-a", "1", "--decimation", "64", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"gain\":null"), std::string::npos) << r.out.substr(0, 600);
    EXPECT_GE(hw.index("GenWaveform(0, 1)"), 0) << "RP_WAVEFORM_SQUARE";
}

TEST(MeasBody, OutputTwoRestartsOutputOne) {
    FakeHw hw;
    loop(hw, 125e6 / 64);
    const auto r = runMeas(hw, {"-c", "2", "-f", "10k", "-a", "1", "--decimation", "64", "--keep", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("GenTriggerSource(0, 1)"), 0) << "output 1 (off) takes the internal trigger";
    const long both = hw.index("GenTriggerOnlyBoth()");
    ASSERT_GE(both, 0);
    EXPECT_LT(hw.index("GenResetChannelSM(0)"), both);
    EXPECT_LT(hw.index("GenResetChannelSM(1)"), both);
    EXPECT_GT(both, hw.index("AcqSetTriggerSrc(8)"));
    EXPECT_TRUE(hw.enabled[2]) << "--keep";
    EXPECT_EQ(hw.count("GenOutDisable(1)"), 1u) << "only while it was set";
    EXPECT_TRUE(rp::scope::readState(2, hw.root())->enabled);
    // output 1 on with an external trigger: no trigger of the generator
    hw.enabled[1] = true;
    hw.source[1] = RP_GEN_TRIG_SRC_EXT_PE;
    EXPECT_EQ(runMeas(hw, {"-c", "2", "-f", "10k", "-a", "1"}).exitCode, 2);
}

TEST(MeasBody, DecimationAndChecks) {
    FakeHw hw;
    // 10 periods of 1 kHz in 16384 samples: 10 ms * 125 MHz / 16384 = 76.3 -> 77
    auto r = runMeas(hw, {"-f", "1k", "-a", "1", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(number(r.out, "decimation"), 77);
    EXPECT_EQ(runMeas(hw, {"-f", "40M", "-a", "1"}).exitCode, 3) << "above a quarter of 125 MHz";
    EXPECT_EQ(runMeas(hw, {"-f", "10", "-a", "1", "--periods", "100"}).exitCode, 3) << "too low for 16384 samples";
    EXPECT_EQ(runMeas(hw, {"-f", "1k", "-a", "3"}).exitCode, 3) << "beyond the output";
    EXPECT_EQ(runMeas(hw, {"-a", "1"}).exitCode, 2) << "--freq is needed";
    EXPECT_EQ(runMeas(hw, {"-f", "1k", "-a", "1"}, facts4in()).exitCode, 7) << "no outputs";
    hw.write("tmp/loaded_fpga.inf", "logic");
    r = runMeas(hw, {"-f", "1k", "-a", "1", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
}

// the examples marked runnable_on_mock on FakeHw, output 1 looped to input 1
TEST(MeasBody, Examples) {
    FakeHw hw;
    loop(hw, 125e6);
    const auto ctx = board::Context::fromFacts(facts125());
    const auto m = meastool::makeMeasure(ctx);
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(m.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return meastool::run(m, ctx, v, out, hw); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 3u);
}
