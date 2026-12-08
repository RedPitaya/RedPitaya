// The body of rp-generate against the fake board: the order of the librp calls, the cleanup, the
// state file, E_BUSY.

#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <string>
#include <vector>

#include "bin_lib/bin_file.h"
#include "gen_body.h"
#include "gen_spec.h"
#include "gen_state.h"
#include "hw_fake.h"
#include "rp-cli/testing.h"

namespace board = rp::cli::board;
using rp::scope::FakeHw;

namespace {

auto facts125() -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = 2;
    f.modelName = "STEMlab 125-14 v1.1";
    f.adcChannels = 2;
    f.dacPresent = true;
    f.dacRateHz = 125000000;
    f.dacChannels = 2;
    f.dacOutFullScaleV = {1, 1, 0, 0};
    f.gpioP = 8;
    f.gpioN = 8;
    return f;
}

auto runGen(FakeHw& hw, const std::vector<std::string>& args) -> rp::cli::testing::RunResult {
    const auto ctx = board::Context::fromFacts(facts125());
    const auto g = gentool::makeGenerate(ctx);
    return rp::cli::testing::runInProcess(g.spec, args,
                                          [&](const rp::cli::Values& v, rp::cli::Output& out) { return gentool::run(g, ctx, v, out, hw); });
}

}  // namespace

TEST(GenBody, SetOneChannel) {
    FakeHw hw;
    const auto r = runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_GE(hw.index("init(0)"), 0);
    EXPECT_LT(hw.index("calibInit()"), hw.index("applyGenCalibration(1)"));
    EXPECT_GE(hw.index("GenFreq(0, 1000)"), 0);
    EXPECT_LT(hw.index("GenOutEnable(0)"), hw.index("GenResetTrigger(0)")) << "the frequency applies on a running channel";
    EXPECT_EQ(hw.count("GenSynchronise"), 0u) << "one channel does not restart the other";
    EXPECT_EQ(hw.count("GenOutDisable(1)"), 0u);
    EXPECT_EQ(hw.calls.back(), "release()") << "librp is released after every other cleanup";
    EXPECT_TRUE(hw.enabled[1]);
    const auto s = gentool::readState(1, hw.root());
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->enabled);
    EXPECT_EQ(s->setBy.value_or("").rfind("rp-generate (pid", 0), 0u);
}

TEST(GenBody, BothChannelsSynchronised) {
    FakeHw hw;
    const auto r = runGen(hw, {"-c", "all", "-f", "1k", "-a", "1"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    EXPECT_EQ(hw.count("GenSynchronise()"), 1u);
    EXPECT_EQ(hw.count("GenResetTrigger"), 0u);
}

TEST(GenBody, AFailureTurnsTheOutputOffAgain) {
    FakeHw hw;
    hw.failures["GenWaveform"] = RP_EOOR;
    const auto r = runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--json"});
    EXPECT_EQ(r.exitCode, 3) << r.out;  // E_RANGE from librp's RP_EOOR
    const long fail = hw.index("GenWaveform(");
    long off = -1;
    for (size_t i = static_cast<size_t>(fail) + 1; i < hw.calls.size(); ++i) {
        if (hw.calls[i] == "GenOutDisable(0)") {
            off = static_cast<long>(i);
        }
    }
    EXPECT_GT(off, fail) << "the cleanup turns output 1 off";
    EXPECT_EQ(hw.calls.back(), "release()");
    EXPECT_FALSE(gentool::readState(1, hw.root())) << "no state file for a setting that failed";
}

TEST(GenBody, StatusAndStop) {
    FakeHw hw;
    ASSERT_EQ(runGen(hw, {"-c", "2", "-w", "square", "-f", "10k", "-a", "0.5"}).exitCode, 0);
    auto r = runGen(hw, {"--status", "-c", "2", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"state\":\"on\""), std::string::npos) << r.out;
    hw.enabled[2] = false;  // turned off by someone else
    r = runGen(hw, {"--status", "-c", "2", "--json"});
    EXPECT_NE(r.out.find("changed_elsewhere"), std::string::npos) << r.out;
    r = runGen(hw, {"--stop", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("GenOutDisable(0)"), 0);
    EXPECT_FALSE(gentool::readState(2, hw.root())->enabled);
}

TEST(GenBody, BusyUnderAnotherImage) {
    FakeHw hw;
    hw.write("tmp/loaded_fpga.inf", "logic");
    const auto r = runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_EQ(hw.index("init("), -1) << "nothing touched";
}

TEST(GenBody, AmplitudeZeroBeforeTheOffset) {
    FakeHw hw;
    // librp checks the offset against the amplitude it has: 0 first (D2)
    const auto r = runGen(hw, {"-c", "1", "-f", "1k", "-a", "0.4", "--offset", "0.7"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    const long zero = hw.index("GenAmp(0, 0)");
    ASSERT_GE(zero, 0);
    EXPECT_LT(zero, hw.index("GenOffset(0, 0.7)"));
    EXPECT_LT(hw.index("GenOffset(0, 0.7)"), hw.index("GenAmp(0, 0.2)"));
}

TEST(GenBody, TheLeftoversOfOtherProgramsAreReset) {
    FakeHw hw;
    ASSERT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1"}).exitCode, 0);
    EXPECT_GE(hw.index("GenAxiSetEnable(0, 0)"), 0) << "not the DMA memory (G8)";
    EXPECT_GE(hw.index("GenSetInitGenValue(0, 0)"), 0) << "the offset (0) before the signal";
    EXPECT_GE(hw.index("GenMode(0, 0)"), 0) << "continuous";
    EXPECT_EQ(hw.count("SetDpinEnableTrigOutput"), 0u) << "DIO0_N is not touched without --trigger-out";
}

TEST(GenBody, StopZeroesAmplitudeAndOffset) {
    FakeHw hw;
    ASSERT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--offset", "0.3"}).exitCode, 0);
    hw.calls.clear();
    const auto r = runGen(hw, {"--stop", "-c", "1", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    // a disabled output keeps its offset (D1)
    EXPECT_LT(hw.index("GenAmp(0, 0)"), hw.index("GenOutDisable(0)"));
    EXPECT_LT(hw.index("GenOffset(0, 0)"), hw.index("GenOutDisable(0)"));
    EXPECT_LT(hw.index("applyGenCalibration(1)"), hw.index("GenOffset(0, 0)"));
    const auto s = gentool::readState(1, hw.root());
    ASSERT_TRUE(s);
    EXPECT_FALSE(s->enabled);
    EXPECT_EQ(s->offsetV.value_or(-1), 0.0);
}

TEST(GenBody, BurstLevelsAndHoldLast) {
    FakeHw hw;
    auto r = runGen(hw, {"-c", "1", "-f", "1M", "-a", "1", "--burst-count", "3", "--burst-period", "10us", "--init-level", "0.1", "--last-level", "-0.2", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("GenBurstPeriodD(0, 10)"), 0) << "microseconds as a double";
    EXPECT_GE(hw.index("GenSetInitGenValue(0, 0.1)"), 0);
    EXPECT_GE(hw.index("GenBurstLastValue(0, -0.2)"), 0);
    EXPECT_NE(r.out.find("\"last_level_v\":-0.2"), std::string::npos) << r.out;

    // the FPGA adds the offset to the levels: librp gets level - offset
    hw.calls.clear();
    r = runGen(hw, {"-c", "1", "-f", "1M", "-a", "0.4", "--offset", "0.2", "--burst-count", "1", "--init-level", "0", "--last-level", "0.5"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    EXPECT_GE(hw.index("GenSetInitGenValue(0, -0.2)"), 0);
    EXPECT_GE(hw.index("GenBurstLastValue(0, 0.3)"), 0);
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1M", "-a", "0.2", "--offset", "0.8", "--burst-count", "1", "--init-level", "-0.9"}).exitCode, 3)
        << "-0.9 - 0.8 is beyond the DAC";

    hw.calls.clear();
    r = runGen(hw, {"-c", "1", "-f", "1M", "-a", "1", "--burst-count", "3", "--hold-last"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    // librp takes the last sample of the buffer it has: after the waveform (D5)
    EXPECT_GT(hw.index("GenSetUseLastSample(0, 1)"), hw.index("GenWaveform(0"));
    EXPECT_TRUE(gentool::readState(1, hw.root())->holdLast.value_or(false));

    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1M", "-a", "1", "--burst-count", "3", "--hold-last", "--last-level", "0"}).exitCode, 2);
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1M", "-a", "1", "--last-level", "0"}).exitCode, 2) << "bursts only";
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1M", "-a", "1", "--burst-count", "30", "--burst-period", "10us"}).exitCode, 3)
        << "30 periods of 1 us do not fit into 10 us";
}

TEST(GenBody, NoStartThenStartTogether) {
    FakeHw hw;
    ASSERT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--no-start"}).exitCode, 0);
    ASSERT_EQ(runGen(hw, {"-c", "2", "-w", "square", "-f", "3k", "-a", "0.5", "--no-start"}).exitCode, 0);
    EXPECT_FALSE(hw.enabled[1]);
    EXPECT_FALSE(hw.enabled[2]);
    EXPECT_EQ(hw.count("GenOutEnable("), 0u);
    auto r = runGen(hw, {"--status", "--json"});
    EXPECT_NE(r.out.find("\"state\":\"ready\""), std::string::npos) << r.out;

    hw.calls.clear();
    r = runGen(hw, {"--start", "-c", "all", "--sync", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_LT(hw.index("GenOutEnableSync(1)"), hw.index("GenSynchronise()"));
    EXPECT_TRUE(hw.enabled[1]);
    EXPECT_TRUE(hw.enabled[2]);
    EXPECT_EQ(r.out.find("\"state\":\"ready\""), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"state\":\"on\""), std::string::npos) << r.out;
    EXPECT_EQ(runGen(hw, {"--start", "--json"}).exitCode, 2) << "nothing waits any more";
}

TEST(GenBody, StartNeedsASetting) {
    FakeHw hw;
    EXPECT_EQ(runGen(hw, {"--start", "-c", "1", "--json"}).exitCode, 2);
    ASSERT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--no-start"}).exitCode, 0);
    EXPECT_EQ(runGen(hw, {"--start", "-c", "all", "--sync"}).exitCode, 2) << "--sync needs both outputs set";
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--sync"}).exitCode, 2) << "--sync goes with --start";
    hw.calls.clear();
    ASSERT_EQ(runGen(hw, {"--start"}).exitCode, 0);
    EXPECT_LT(hw.index("GenOutEnable(0)"), hw.index("GenResetTrigger(0)"));
    EXPECT_EQ(hw.count("GenOutEnable(1)"), 0u);
}

TEST(GenBody, TriggerNow) {
    FakeHw hw;
    ASSERT_EQ(runGen(hw, {"-c", "all", "-f", "1M", "-a", "1", "--burst-count", "1"}).exitCode, 0);
    hw.calls.clear();
    ASSERT_EQ(runGen(hw, {"--trigger-now", "-c", "1"}).exitCode, 0);
    EXPECT_GE(hw.index("GenResetTrigger(0)"), 0);
    hw.calls.clear();
    ASSERT_EQ(runGen(hw, {"--trigger-now"}).exitCode, 0);
    EXPECT_EQ(hw.count("GenSynchronise()"), 1u);

    ASSERT_EQ(runGen(hw, {"-c", "2", "-f", "1M", "-a", "1", "--burst-count", "1", "--trigger", "ext_pe", "--debounce", "1us"}).exitCode, 0);
    EXPECT_GE(hw.index("GenSetExtTriggerDebouncerUs(1)"), 0);
    EXPECT_EQ(runGen(hw, {"--trigger-now", "-c", "2"}).exitCode, 2) << "output 2 waits for the external trigger";
    ASSERT_EQ(runGen(hw, {"--stop", "-c", "1"}).exitCode, 0);
    EXPECT_EQ(runGen(hw, {"--trigger-now", "-c", "1"}).exitCode, 2) << "output 1 is off";
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--debounce", "1us"}).exitCode, 2) << "--debounce needs an external trigger";
}

TEST(GenBody, TriggerOutputAndModelChecks) {
    FakeHw hw;
    ASSERT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--trigger-out", "dac"}).exitCode, 0);
    EXPECT_LT(hw.index("SetSourceTrigOutput(1)"), hw.index("SetDpinEnableTrigOutput(1)"));
    hw.calls.clear();
    ASSERT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--trigger-out", "off"}).exitCode, 0);
    EXPECT_GE(hw.index("SetDpinEnableTrigOutput(0)"), 0);
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--temp-protection", "on"}).exitCode, 7) << "250-12 only";
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "0", "-a", "1"}).exitCode, 3) << "frequency 0 (D9)";
}

TEST(GenBody, ArbFileCsv) {
    FakeHw hw;
    hw.write("pulse.csv", "ch1_v\n0\n0.25\n0.5\n# a comment\n-0.25\n\n");
    const std::string path = hw.root() + "/pulse.csv";
    const auto r = runGen(hw, {"-c", "1", "--arb-file", path, "-f", "1k", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("GenArbWaveform(0, *, 4)"), 0) << "4 samples";
    EXPECT_GE(hw.index("GenAmp(0, 0.5)"), 0) << "the amplitude is the largest |volts|";
    EXPECT_GE(hw.index("GenWaveform(0, 7)"), 0) << "RP_WAVEFORM_ARBITRARY";
    EXPECT_NE(r.out.find("\"amplitude_vpp\":1"), std::string::npos) << r.out;
    EXPECT_EQ(gentool::readState(1, hw.root())->arbFile.value_or(""), path);

    // librp would hold sample 16383 of its buffer (D18): the last sample of the file, -0.25 V
    hw.calls.clear();
    ASSERT_EQ(runGen(hw, {"-c", "1", "--arb-file", path, "-f", "1k", "--burst-count", "1", "--hold-last"}).exitCode, 0);
    EXPECT_GE(hw.index("GenBurstLastValue(0, -0.25)"), 0);
    EXPECT_GE(hw.index("GenSetUseLastSample(0, 0)"), 0);
    EXPECT_TRUE(gentool::readState(1, hw.root())->holdLast.value_or(false));

    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", path, "-f", "1k", "-a", "1"}).exitCode, 2) << "the file gives the amplitude";
    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", hw.root() + "/none.csv", "-f", "1k"}).exitCode, 10);
    hw.write("two.csv", "0,1\n");
    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", hw.root() + "/two.csv", "-f", "1k"}).exitCode, 2);
    hw.write("zero.csv", "0\n0\n");
    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", hw.root() + "/zero.csv", "-f", "1k"}).exitCode, 2);
    hw.write("big.csv", "2\n");
    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", hw.root() + "/big.csv", "-f", "1k"}).exitCode, 3) << "2 V beyond the 1 V output";
    std::string longFile;
    for (int i = 0; i < 16385; ++i) {
        longFile += "0.1\n";
    }
    hw.write("long.csv", longFile);
    const auto l = runGen(hw, {"-c", "1", "--arb-file", hw.root() + "/long.csv", "-f", "1k", "--json"});
    EXPECT_EQ(l.exitCode, 3) << l.out;
    EXPECT_NE(l.out.find("16385 samples"), std::string::npos) << l.out;
}

TEST(GenBody, ArbFileBin) {
    FakeHw hw;
    bin_lib::FileInfo info;
    info.source = bin_lib::Source::ADC;
    info.clock = 125000000;
    bin_lib::ChannelInfo ch;
    ch.type = bin_lib::SampleType::INT16;
    ch.flags = bin_lib::CHANNEL_FLAG_SCALE;
    ch.voltsPerCount = 0.001f;
    ch.offsetV = 0;
    info.channels.push_back(ch);
    std::vector<uint8_t> bytes = bin_lib::fileHeader(info);
    const std::vector<int16_t> samples = {0, 100, 200, -300, 0, 100};
    bin_lib::BlockInfo block;
    block.channel = 0;
    block.samples = samples.size();
    bin_lib::appendBlock(bytes, block, samples.data(), static_cast<uint32_t>(samples.size() * sizeof(int16_t)));
    const std::string path = hw.root() + "/capture.bin";
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));

    const auto r = runGen(hw, {"-c", "1", "--arb-file", path, "-f", "10k", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("GenArbWaveform(0, *, 6)"), 0);
    EXPECT_GE(hw.index("GenAmp(0, 0.3)"), 0) << "-300 counts * 1 mV";
}

namespace {

// 100 samples of a sine, one period, in volts (0.4 V peak)
auto writeSine(FakeHw& hw, const std::string& name, int samples) -> std::string {
    std::string text;
    for (int i = 0; i < samples; ++i) {
        text += std::to_string(0.4 * std::sin(2 * 3.141592653589793 * i / samples)) + "\n";
    }
    hw.write(name, text);
    return hw.root() + "/" + name;
}

}  // namespace

TEST(GenBodyAxi, PlaysFromTheTopOfTheMemory) {
    FakeHw hw;
    const std::string path = writeSine(hw, "sine.csv", 100);
    const auto r = runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "1k", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    // 100 samples repeated 16 times fill 3200 bytes, a multiple of 0x80, at the top of the region
    // from a page boundary
    EXPECT_GE(hw.index("GenAxiReserveMemory(0, 83881984, 83885184)"), 0) << r.out;
    EXPECT_GE(hw.index("GenAxiSetDecimationFactor(0, 1250)"), 0) << "125 MHz / 100 samples / 1 kHz";
    EXPECT_GE(hw.index("GenAxiWriteWaveform(0, *, 1600)"), 0);
    EXPECT_LT(hw.index("GenAxiSetEnable(0, 1)"), hw.index("GenOutEnable(0)"));
    EXPECT_EQ(hw.count("GenFreq"), 0u);
    EXPECT_EQ(hw.count("GenArbWaveform"), 0u) << "not the 16384-sample buffer";
    EXPECT_NE(r.out.find("\"axi\":true"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"frequency_hz\":1000"), std::string::npos) << r.out;
    EXPECT_GE(hw.index("AxiGetUsedRanges"), 0) << "the registers are asked";

    // output 2 goes below output 1, which keeps playing
    ASSERT_EQ(runGen(hw, {"-c", "2", "--arb-file", path, "--axi", "-f", "1k"}).exitCode, 0);
    EXPECT_GE(hw.index("GenAxiReserveMemory(1, 83877888, 83881088)"), 0);
    // output 1 set again: its old place is free for it
    hw.calls.clear();
    ASSERT_EQ(runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "2k"}).exitCode, 0);
    EXPECT_GE(hw.index("GenAxiReserveMemory(0, 83881984, 83885184)"), 0);

    // --stop gives the memory back
    ASSERT_EQ(runGen(hw, {"--stop"}).exitCode, 0);
    EXPECT_FALSE(hw.axiGen[0].enabled);
    EXPECT_FALSE(hw.axiGen[1].enabled);
    EXPECT_FALSE(gentool::readState(1, hw.root())->axi.has_value());
}

TEST(GenBodyAxi, LongerThanTheBuffer) {
    FakeHw hw;
    const std::string path = writeSine(hw, "long.csv", 100000);
    const auto r = runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_GE(hw.index("GenAxiWriteWaveform(0, *, 200000)"), 0) << "100000 samples twice: 400000 bytes, a multiple of 0x80";
    EXPECT_GE(hw.index("GenAxiSetDecimationFactor(0, 1)"), 0) << "no --freq: one sample a clock";
    EXPECT_NE(r.out.find("\"frequency_hz\":1250"), std::string::npos) << r.out;
    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", path, "-f", "1k"}).exitCode, 3) << "without --axi: 16384 samples at most";
}

TEST(GenBodyAxi, MemoryInUse) {
    FakeHw hw;
    const std::string path = writeSine(hw, "sine.csv", 100);
    // another program left output 2 playing from all of the memory
    hw.axiOther.push_back({RP_AXI_USER_GEN, RP_CH_2, FakeHw::kAxiStart, FakeHw::kAxiStart + FakeHw::kAxiSize});
    auto r = runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "1k", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_NE(r.out.find("rp-generate --stop --channel 2"), std::string::npos) << r.out;
    EXPECT_FALSE(hw.enabled[1]);

    // an input bit left by a program that ended (nobody holds fast_adc): not in use
    hw.axiOther.clear();
    hw.axiOther.push_back({RP_AXI_USER_ACQ, RP_CH_1, FakeHw::kAxiStart, FakeHw::kAxiStart + FakeHw::kAxiSize});
    r = runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "1k", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
}

TEST(GenBodyAxi, Checks) {
    FakeHw hw;
    const std::string path = writeSine(hw, "sine.csv", 100);
    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "10M"}).exitCode, 3) << "above 125 MHz / 100";
    EXPECT_EQ(runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "1k", "--burst-count", "2"}).exitCode, 2);
    EXPECT_EQ(runGen(hw, {"-c", "1", "-f", "1k", "-a", "1", "--axi"}).exitCode, 2) << "--axi needs --arb-file";
    const auto r = runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "1.0003k", "--json"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out.find("the nearest to --freq"), std::string::npos) << "within 0.1 %";
    const auto w = runGen(hw, {"-c", "1", "--arb-file", path, "--axi", "-f", "500k", "--json"});
    EXPECT_NE(w.out.find("the nearest to --freq"), std::string::npos) << w.out;
}

// the examples marked runnable_on_mock, in their order, on one FakeHw
TEST(GenBody, Examples) {
    FakeHw hw;
    const auto ctx = board::Context::fromFacts(facts125());
    const auto g = gentool::makeGenerate(ctx);
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(g.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return gentool::run(g, ctx, v, out, hw); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 9u);
    EXPECT_FALSE(hw.enabled[0]) << "the last example stops every output";
    EXPECT_FALSE(hw.enabled[1]);
}
