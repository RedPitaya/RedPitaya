// The body of rp-generate against the fake board: the order of the librp calls, the cleanup, the
// state file, E_BUSY.

#include <gtest/gtest.h>

#include <string>
#include <vector>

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

struct Run {
    rp::cli::testing::RunResult r;
};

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
