// The body of rp-acquire against the fake board: the order of the librp calls, the summary of the
// samples the board gives, the cleanup of the split trigger, the timeout, E_BUSY.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "acq_body.h"
#include "acq_spec.h"
#include "hw_fake.h"
#include "rp-cli/testing.h"

namespace board = rp::cli::board;
using rp::scope::FakeHw;

namespace {

auto facts125() -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = 2;
    f.modelName = "STEMlab 125-14 v1.1";
    f.adcRateHz = 125000000;
    f.adcChannels = 2;
    f.adcBits = 14;
    f.adcFullScaleV = 1;
    f.adcGainLv = {1, 1, 0, 0};
    f.adcGainHv = {20, 20, 0, 0};
    f.adcLvHv = true;
    f.dacPresent = true;
    f.dacChannels = 2;
    f.dacRateHz = 125000000;
    return f;
}

auto runAcq(FakeHw& hw, const std::vector<std::string>& args) -> rp::cli::testing::RunResult {
    const auto ctx = board::Context::fromFacts(facts125());
    const auto a = acqtool::makeAcquire(ctx);
    return rp::cli::testing::runInProcess(a.spec, args,
                                          [&](const rp::cli::Values& v, rp::cli::Output& out) { return acqtool::run(a, ctx, v, out, hw); });
}

// the number after the first "key": in the envelope (rp-cli writes JSON, it does not read it)
auto number(const std::string& out, const std::string& key) -> double {
    const auto p = out.find("\"" + key + "\":");
    return p == std::string::npos ? NAN : std::strtod(out.c_str() + p + key.size() + 3, nullptr);
}

}  // namespace

TEST(AcqBody, CaptureNowSummary) {
    FakeHw hw;
    // 125 MHz / 8: a 100 kHz sine of 4096 counts on input 1, 0 on input 2
    hw.signal = [](int ch, uint32_t i) {
        return ch == 1 ? static_cast<int16_t>(std::lround(4096 * std::sin(2 * 3.141592653589793 * 100e3 * (i % 16384) * 8 / 125e6))) : int16_t(0);
    };
    const auto r = runAcq(hw, {"-n", "16384", "--decimation", "8", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    // channels[0] comes first in the envelope
    EXPECT_NEAR(number(r.out, "frequency_hz"), 100e3, 1) << r.out.substr(0, 400);
    EXPECT_NEAR(number(r.out, "peak_to_peak_v"), 1.0, 0.01) << "4096 counts * 2 / 8192";
    EXPECT_LT(hw.index("calibInit()"), hw.index("AcqReset()")) << "the calibration is read before the reset (once from the EEPROM)";
    EXPECT_LT(hw.index("AcqReset()"), hw.index("AcqStart()"));
    EXPECT_GE(hw.index("AcqSetDecimationFactor(8)"), 0);
    EXPECT_EQ(hw.count("GenOutDisable"), 0u) << "the generator is not touched";
    EXPECT_EQ(hw.calls.back(), "release()");
}

TEST(AcqBody, TimeoutStopsTheAcquisition) {
    FakeHw hw;
    hw.triggers = false;
    const auto r = runAcq(hw, {"-t", "ch1_pe", "-l", "0.1", "--timeout", "50ms", "--json"});
    EXPECT_EQ(r.exitCode, 5) << r.out;
    EXPECT_NE(r.out.find("the trigger (ch1_pe at 0.1 V)"), std::string::npos) << r.out;
    EXPECT_GT(hw.index("AcqStop()"), hw.index("AcqStart()")) << "the cleanup stops it";
    EXPECT_EQ(hw.calls.back(), "release()");
}

TEST(AcqBody, SplitTriggerIsTurnedOffAtTheEnd) {
    FakeHw hw;
    const auto r = runAcq(hw, {"--trigger1", "ch1_pe", "--trigger2", "ch2_ne", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_NE(r.out.find("\"split\":true"), std::string::npos) << r.out.substr(0, 300);
    const long on = hw.index("AcqSetSplitTrigger(1)");
    const long off = hw.index("AcqSetSplitTrigger(0)");
    ASSERT_GE(on, 0);
    EXPECT_GT(off, on);
    EXPECT_EQ(hw.calls[hw.calls.size() - 2], "AcqSetSplitTrigger(0)") << "the last write before librp is released";
}

TEST(AcqBody, BusyUnderAnotherImage) {
    FakeHw hw;
    hw.write("tmp/loaded_fpga.inf", "logic");
    const auto r = runAcq(hw, {"--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_EQ(hw.index("init("), -1);
}

TEST(AcqBody, AxiBuffersAvoidAPlayingOutput) {
    FakeHw hw;
    // rp-generate --axi left output 1 playing from the lowest 48 MiB
    hw.axiGen[0] = {FakeHw::kAxiStart, FakeHw::kAxiStart + (48u << 20), true};
    auto r = runAcq(hw, {"-n", "1M", "--axi", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    const uint32_t first = FakeHw::kAxiStart + (48u << 20);
    EXPECT_GE(hw.index("AcqAxiSetBufferSamples(0, " + std::to_string(first) + ", 1048576)"), 0) << "above the waveform";
    EXPECT_GE(hw.index("AcqAxiSetBufferSamples(1, " + std::to_string(first + (2u << 20)) + ", 1048576)"), 0);
    EXPECT_TRUE(hw.axiGen[0].enabled) << "the output plays on";

    // 12 MiB per input: one fits into the 16 MiB left, two do not
    r = runAcq(hw, {"-n", "6M", "--axi", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_NE(r.out.find("rp-generate --stop --channel 1"), std::string::npos) << r.out;
    EXPECT_EQ(runAcq(hw, {"-n", "20M", "--axi", "--json"}).exitCode, 3) << "more than the region holds per input";
}
