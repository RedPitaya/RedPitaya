// The body of rp-acquire against the fake board: the order of the librp calls, the summary of the
// samples the board gives, the cleanup of the split trigger, the timeout, E_BUSY.

#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <cstdlib>
#include <string>
#include <vector>

#include "acq_body.h"
#include "bin_lib/bin_file.h"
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
    // rp_AcqStop alone leaves the trigger armed (scope audit 3.1): the reset disarms it
    EXPECT_GT(hw.index("AcqResetFpga()"), hw.index("AcqStop()"));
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

TEST(AcqBody, TriggerTimeAndSettings) {
    FakeHw hw;
    const auto r = runAcq(hw, {"-t", "ch1_pe", "-l", "0.2", "--pre-trigger-time", "1us", "--averaging", "off", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(number(r.out, "trigger_time_ns"), 1e9) << r.out.substr(0, 600);
    EXPECT_EQ(number(r.out, "pre_trigger_samples"), 125) << "1 us at 125 MHz";
    EXPECT_GE(hw.index("AcqSetTriggerDelayDirect(16259)"), 0);
    EXPECT_GE(hw.index("AcqSetAveraging(0)"), 0);
    EXPECT_NE(r.out.find("\"averaging\":false"), std::string::npos);
    EXPECT_EQ(hw.count("SetDpinEnableTrigOutput"), 0u) << "DIO0_N untouched without --trigger-out";
}

TEST(AcqBody, GeneratorTriggerAndChecks) {
    FakeHw hw;
    auto r = runAcq(hw, {"-t", "awg_pe", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("AcqSetTriggerSrc(8)"), 0) << "RP_TRIG_SRC_AWG_PE";
    EXPECT_NE(r.out.find("\"level_v\":null"), std::string::npos);
    EXPECT_EQ(runAcq(hw, {"-t", "awg_pe", "-l", "0.1"}).exitCode, 2) << "no level for the generator trigger";
    EXPECT_EQ(runAcq(hw, {"-l", "0.1"}).exitCode, 2) << "no level with now (A22)";
    EXPECT_EQ(runAcq(hw, {"-t", "ch1_pe", "--debounce", "1us"}).exitCode, 2) << "the debouncer is of the external trigger";
    EXPECT_EQ(runAcq(hw, {"--count", "3"}).exitCode, 2) << "--count goes with --series";
    hw.calls.clear();
    ASSERT_EQ(runAcq(hw, {"-t", "ext_pe", "--debounce", "1us", "--trigger-out", "adc"}).exitCode, 0);
    EXPECT_GE(hw.index("AcqSetExtTriggerDebouncerUs(1)"), 0);
    EXPECT_LT(hw.index("SetSourceTrigOutput(0)"), hw.index("SetDpinEnableTrigOutput(1)"));
}

TEST(AcqBody, SplitLevelGoesToTheSourceComparator) {
    FakeHw hw;
    // input 1 captured on a rising edge of input 2 (P3: acquire_p wrote comparator 1)
    auto r = runAcq(hw, {"--trigger1", "ch2_pe", "--level1", "0.3", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("AcqSetTriggerLevel(1, 0.3)"), 0);
    EXPECT_EQ(hw.index("AcqSetTriggerLevel(0"), -1);
    EXPECT_LT(hw.index("AcqSetAveraging(1)"), hw.index("AcqSetSplitTrigger(1)")) << "before the split mode (scope audit 3.3)";
    EXPECT_EQ(runAcq(hw, {"--trigger1", "ch2_pe", "--level1", "0.3", "--trigger2", "ch2_pe", "--level2", "0.1"}).exitCode, 2) << "one comparator, two levels";
}

TEST(AcqBody, AxiBufferRoundedToEight) {
    FakeHw hw;
    const auto r = runAcq(hw, {"-n", "20001", "--axi", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("AcqAxiSetBufferSamples(0, " + std::to_string(FakeHw::kAxiStart) + ", 20008)"), 0) << "librp takes multiples of 8 (A11)";
    EXPECT_GE(hw.index("AcqAxiGetDataRaw(0, 0, *"), 0);
}

TEST(AcqBody, Series) {
    FakeHw hw;
    hw.signal = [](int ch, uint32_t i) { return ch == 1 ? static_cast<int16_t>(i % 64 < 32 ? 2000 : -2000) : int16_t(0); };
    const auto r = runAcq(hw, {"--series", "--count", "3", "-n", "1024", "-t", "ch1_pe", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(hw.count("AcqStart()"), 3u);
    EXPECT_EQ(hw.count("calibInit()"), 1u) << "set up once";
    // the FPGA clock of the fake: 1 ms between the triggers
    const auto third = r.out.find("\"index\":2");
    ASSERT_NE(third, std::string::npos) << r.out.substr(0, 400);
    EXPECT_NEAR(number(r.out.substr(third), "trigger_offset_s"), 0.002, 1e-12);
    EXPECT_NEAR(number(r.out.substr(third), "peak_to_peak_v"), 4000.0 / 8192, 1e-6) << "+-2000 counts";
    EXPECT_NE(r.out.find("\"count\":3"), std::string::npos);
}

TEST(AcqBody, SeriesIntoOneBinFile) {
    FakeHw hw;
    const std::string path = hw.root() + "/series.bin";
    const auto r = runAcq(hw, {"--series", "--count", "3", "-n", "1024", "-t", "ext_pe", "--out", path, "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    bin_lib::FileReader f;
    ASSERT_TRUE(f.open(path)) << f.error();
    ASSERT_EQ(f.info().channels.size(), 2u);
    EXPECT_EQ(f.samples(0, false), 3u * 1024);
    // between the captures: 1 ms of the FPGA clock at 125 MHz, less the 1024 captured
    const auto gaps = f.gaps(0);
    ASSERT_EQ(gaps.size(), 2u);
    EXPECT_EQ(gaps[0].wait, 125000u - 1024);
    EXPECT_EQ(gaps[0].lost, 0u);
    EXPECT_EQ(f.samples(0, true), 3u * 1024 + 2 * (125000u - 1024));

    const std::string csv = hw.root() + "/series.csv";
    ASSERT_EQ(runAcq(hw, {"--series", "--count", "2", "-n", "16", "--channel", "1", "--out", csv}).exitCode, 0);
    std::ifstream in(csv);
    std::string head;
    std::getline(in, head);
    EXPECT_EQ(head, "capture,time_s,ch1_v");
    size_t rows = 0;
    for (std::string line; std::getline(in, line);) {
        ++rows;
    }
    EXPECT_EQ(rows, 32u);
}

TEST(AcqBody, Status) {
    FakeHw hw;
    hw.axiOther.push_back({RP_AXI_USER_GEN, RP_CH_1, FakeHw::kAxiStart, FakeHw::kAxiStart + 4096});
    auto r = runAcq(hw, {"--status", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"trigger_source\":\"disabled\""), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"user\":\"output\""), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"busy_by\":null"), std::string::npos) << r.out;
    EXPECT_EQ(hw.count("AcqStart"), 0u) << "status only reads";
    EXPECT_EQ(hw.count("AcqReset"), 0u);
    hw.write("tmp/loaded_fpga.inf", "logic");
    r = runAcq(hw, {"--status", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"image\":\"logic\""), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"trigger_source\":null"), std::string::npos) << r.out;
}

// the examples marked runnable_on_mock on FakeHw
TEST(AcqBody, Examples) {
    FakeHw hw;
    const auto ctx = board::Context::fromFacts(facts125());
    const auto a = acqtool::makeAcquire(ctx);
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(a.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return acqtool::run(a, ctx, v, out, hw); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 2u);
}
