// The named form of lcr on the build host: the table on several models, the choice of the form,
// the body against a fake board (module, shunt ranging, waits, locks, cleanup).

#include <gtest/gtest.h>

#include <csignal>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include "lcr_body.h"
#include "lcr_hw.h"
#include "lcr_spec.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/locks.h"
#include "rp-cli/testing.h"
#include "rp-cli/wait.h"

namespace board = rp::cli::board;
using namespace std::chrono_literals;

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
    f.dacOutFullScaleV = {1, 1, 0, 0};
    f.genMinHz = 1;
    f.genMaxHz = 50000000;
    return f;
}

auto facts4in() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 10;
    f.modelName = "STEMlab 125-14 4-Input v1.3";
    f.adcChannels = 4;
    f.dacPresent = false;
    f.dacChannels = 0;
    f.dacRateHz = 0;
    f.dacOutFullScaleV = {0, 0, 0, 0};
    return f;
}

auto facts250() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 13;
    f.modelName = "SIGNALlab 250-12 v1.2";
    f.adcRateHz = 250000000;
    f.adcBits = 12;
    f.adcAcDc = true;
    f.dacRateHz = 250000000;
    f.dacOutFullScaleV = {2, 2, 0, 0};
    f.genMaxHz = 125000000;
    return f;
}

auto facts122() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 3;
    f.modelName = "SDRlab 122-16 v1.0";
    f.adcRateHz = 122880000;
    f.dacRateHz = 122880000;
    f.genMinHz = 300000;
    f.genMaxHz = 61440000;
    return f;
}

auto facts250v10() -> board::BoardFacts {
    auto f = facts250();
    f.modelId = 11;
    f.modelName = "SIGNALlab 250-12 v1.0";
    return f;
}

// The LCR meter of a fake board: every call recorded, the shunt sequence of the automatic ranging
// given by the test, its own file tree.
class FakeLcrHw final : public lcrtool::LcrHw {
   public:
    FakeLcrHw() {
        static int count = 0;
        m_root = (std::filesystem::temp_directory_path() / ("lcr_fake_" + std::to_string(::getpid()) + "_" + std::to_string(++count))).string();
        std::filesystem::remove_all(m_root);
        const std::string header = "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n";
        write("tmp/loaded_fpga.inf", "v0.94");
        write("configfs/device-tree/overlays/Full/status", "applied\n");
        write("opt/redpitaya/fpga/z10_125/v0.94/fpga.bin", "");
        write("proc/net/tcp", header);
        write("proc/net/tcp6", header);
        write("proc/locks", "");
        std::filesystem::create_directories(std::filesystem::path(m_root) / "run/redpitaya");
    }
    ~FakeLcrHw() override {
        std::error_code ec;
        std::filesystem::remove_all(m_root, ec);
    }
    auto write(const std::string& relative, const std::string& text) const -> void {
        const auto p = std::filesystem::path(m_root) / relative;
        std::filesystem::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    auto root() const -> std::string override { return m_root; }

    auto moduleConnected() -> bool override {
        calls.push_back("moduleConnected()");
        return connected;
    }
    auto init() -> int override {
        calls.push_back("init()");
        return initCode;
    }
    auto setDcCoupling() -> void override { calls.push_back("setDcCoupling()"); }
    auto setShunt(int index) -> int override {
        calls.push_back("setShunt(" + std::to_string(index) + ")");
        m_fixed = index;
        return 0;
    }
    auto start(unsigned freqHz) -> int override {
        calls.push_back("start(" + std::to_string(freqHz) + ")");
        return 0;
    }
    auto shunt() -> int override {
        ++polls;
        if (onPoll) {
            onPoll(polls);
        }
        if (m_fixed >= 0) {
            return m_fixed;
        }
        if (ranging.empty()) {
            return 2;
        }
        const size_t i = std::min(static_cast<size_t>(polls - 1), ranging.size() - 1);
        return ranging[i];
    }
    auto read(lcrtool::LcrData* d) -> int override {
        calls.push_back("read()");
        *d = data;
        return readCode;
    }
    auto release() -> void override { calls.push_back("release()"); }

    auto index(const std::string& call) const -> long {
        for (size_t i = 0; i < calls.size(); ++i) {
            if (calls[i] == call) {
                return static_cast<long>(i);
            }
        }
        return -1;
    }

    std::vector<std::string> calls;
    std::vector<int> ranging;  // the shunt of each poll in auto mode (the last one repeats)
    std::function<void(int)> onPoll;
    lcrtool::LcrData data;
    bool connected = true;
    int initCode = 0;
    int readCode = 0;
    int polls = 0;

   private:
    std::string m_root;
    int m_fixed = -1;
};

auto runLcr(FakeLcrHw& hw, const std::vector<std::string>& args, const board::BoardFacts& f = facts125()) -> rp::cli::testing::RunResult {
    const auto ctx = board::Context::fromFacts(f);
    const auto l = lcrtool::makeLcr(ctx);
    return rp::cli::testing::runInProcess(l.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return lcrtool::run(l, ctx, v, out, hw, 20ms); });
}

auto number(const std::string& text, const std::string& key) -> double {
    const auto p = text.find("\"" + key + "\":");
    return p == std::string::npos ? NAN : std::strtod(text.c_str() + p + key.size() + 3, nullptr);
}

auto has(const std::string& text, const std::string& what) -> bool { return text.find(what) != std::string::npos; }

// 1 kOhm in series with 1 uF at 1 kHz, roughly
auto sample() -> lcrtool::LcrData {
    lcrtool::LcrData d;
    d.z = 1012.6;
    d.phase = -9.04;
    d.cs = 1e-6;
    d.rs = 1000;
    d.ls = NAN;
    d.q = 0.159;
    d.d = 6.28;
    d.xs = -159.15;
    d.yAbs = 1 / 1012.6;
    d.phaseY = 9.04;
    return d;
}

}  // namespace

TEST(LcrSpec, EveryModelTableIsValid) {
    for (const auto& f : {facts125(), facts250(), facts250v10(), facts4in(), facts122()}) {
        const auto l = lcrtool::makeLcr(board::Context::fromFacts(f));
        EXPECT_TRUE(l.spec.validate().empty()) << f.modelName << ": " << l.spec.validate().front();
        const auto lint = rp::cli::lintNames(l.spec);
        EXPECT_TRUE(lint.empty()) << f.modelName << ": " << lint.front();
        const auto ex = rp::cli::checkExamples(l.spec);
        EXPECT_TRUE(ex.empty()) << f.modelName << ": " << ex.front();
        EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(l.spec)).empty()) << f.modelName;
    }
}

TEST(LcrSpec, Models) {
    EXPECT_TRUE(lcrtool::modelSupported(board::Context::fromFacts(facts125())));
    EXPECT_TRUE(lcrtool::modelSupported(board::Context::fromFacts(facts250())));
    EXPECT_TRUE(lcrtool::modelSupported(board::Context::fromFacts(facts122())));
    std::string why;
    EXPECT_FALSE(lcrtool::modelSupported(board::Context::fromFacts(facts250v10()), &why));
    EXPECT_TRUE(has(why, "librpapp_lcr")) << why;
    EXPECT_FALSE(lcrtool::modelSupported(board::Context::fromFacts(facts4in()), &why));
    EXPECT_TRUE(has(why, "no outputs")) << why;
}

TEST(LcrSpec, NamedFormAndShunts) {
    const auto named = [](std::vector<std::string> args) {
        args.insert(args.begin(), "lcr");
        std::vector<char*> argv;
        for (auto& a : args) {
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);
        return lcrtool::isNamedForm(static_cast<int>(args.size()), argv.data());
    };
    EXPECT_FALSE(named({}));
    EXPECT_FALSE(named({"1000", "100"}));
    EXPECT_FALSE(named({"1000", "auto", "-v"}));
    EXPECT_FALSE(named({"-s", "3"}));
    EXPECT_TRUE(named({"--freq", "1k"}));
    EXPECT_TRUE(named({"--describe"}));
    EXPECT_EQ(lcrtool::shuntIndex("auto"), -1);
    EXPECT_EQ(lcrtool::shuntIndex("10"), 0);
    EXPECT_EQ(lcrtool::shuntIndex("1M"), 5);
    EXPECT_EQ(lcrtool::shuntOhm(5), 1.3e6);
}

TEST(LcrBody, AutoJson) {
    FakeLcrHw hw;
    hw.ranging = {5, 3, 2, 2};
    hw.data = sample();
    const auto r = runLcr(hw, {"--freq", "1k", "--json"}, facts250());
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(number(r.out, "frequency_hz"), 1000);
    EXPECT_EQ(number(r.out, "shunt_ohm"), 1000);
    EXPECT_TRUE(has(r.out, "\"shunt_auto\":true"));
    EXPECT_TRUE(has(r.out, "\"correction\":false"));
    EXPECT_NEAR(number(r.out, "z_ohm"), 1012.6, 1e-9);
    EXPECT_NEAR(number(r.out, "cs_f"), 1e-6, 1e-15);
    EXPECT_TRUE(has(r.out, "\"ls_h\":null")) << "NaN is null";
    EXPECT_GE(hw.polls, 4) << "polled until two equal";
    // order: module, init, DC coupling (AC/DC model), shunt, start, read, release last
    EXPECT_LT(hw.index("moduleConnected()"), hw.index("init()"));
    EXPECT_LT(hw.index("init()"), hw.index("setDcCoupling()"));
    EXPECT_LT(hw.index("setDcCoupling()"), hw.index("setShunt(-1)"));
    EXPECT_LT(hw.index("setShunt(-1)"), hw.index("start(1000)"));
    EXPECT_LT(hw.index("start(1000)"), hw.index("read()"));
    EXPECT_EQ(hw.calls.back(), "release()");
    EXPECT_NO_THROW(board::SubsystemLock::take("fast_dac", "test", hw.root()));
    EXPECT_NO_THROW(board::SubsystemLock::take("fast_adc", "test", hw.root()));
}

TEST(LcrBody, FixedShuntTextAndCorrection) {
    FakeLcrHw hw;
    hw.data = sample();
    hw.write("opt/redpitaya/www/apps/lcr_meter/CALIB_OPEN", "");
    hw.write("opt/redpitaya/www/apps/lcr_meter/CALIB_SHORT", "");
    auto r = runLcr(hw, {"--freq", "100k", "--shunt", "100", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(hw.index("setDcCoupling()"), -1) << "no AC/DC setting on the 125-14";
    EXPECT_GE(hw.index("setShunt(1)"), 0);
    EXPECT_EQ(number(r.out, "shunt_ohm"), 100);
    EXPECT_TRUE(has(r.out, "\"shunt_auto\":false"));
    EXPECT_TRUE(has(r.out, "\"correction\":true"));
    r = runLcr(hw, {"--freq", "1k", "--shunt", "1k"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, "Frequency")) << r.out;
    EXPECT_TRUE(has(r.out, "|Z|")) << r.out;
    EXPECT_TRUE(has(r.out, "Cs")) << r.out;
}

TEST(LcrBody, AutoRangingTimeout) {
    FakeLcrHw hw;
    hw.ranging.resize(1000);
    for (size_t i = 0; i < hw.ranging.size(); ++i) {
        hw.ranging[i] = static_cast<int>(i % 2);
    }
    const auto r = runLcr(hw, {"--freq", "1k", "--timeout", "100ms", "--json"});
    EXPECT_EQ(r.exitCode, 5) << r.out;
    EXPECT_TRUE(has(r.out, "E_TIMEOUT"));
    EXPECT_EQ(hw.index("read()"), -1);
    EXPECT_EQ(hw.calls.back(), "release()");
}

TEST(LcrBody, SignalStops) {
    FakeLcrHw hw;
    hw.ranging = std::vector<int>(1000);
    for (size_t i = 0; i < hw.ranging.size(); ++i) {
        hw.ranging[i] = static_cast<int>(i % 2);
    }
    hw.onPoll = [](int n) {
        if (n == 3) {
            rp::cli::detail::noteSignal(SIGTERM);
        }
    };
    const auto r = runLcr(hw, {"--freq", "1k", "--json"});
    EXPECT_EQ(r.exitCode, 130) << r.out;
    EXPECT_TRUE(has(r.out, "E_INTERRUPTED"));
    EXPECT_EQ(hw.calls.back(), "release()") << "outputs off through lcrApp_LcrRelease";
}

TEST(LcrBody, Checks) {
    FakeLcrHw hw;
    hw.connected = false;
    auto r = runLcr(hw, {"--freq", "1k", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_TRUE(has(r.out, "0x20")) << r.out;
    EXPECT_EQ(hw.index("init()"), -1);
    hw.connected = true;
    EXPECT_EQ(runLcr(hw, {"--freq", "1k"}, facts4in()).exitCode, 7);
    EXPECT_EQ(runLcr(hw, {"--freq", "1k"}, facts250v10()).exitCode, 7);
    EXPECT_EQ(runLcr(hw, {"--freq", "2M"}).exitCode, 3);
    EXPECT_EQ(runLcr(hw, {"--freq", "0"}).exitCode, 3);
    EXPECT_EQ(runLcr(hw, {"--freq", "1k", "--shunt", "47"}).exitCode, 2);
    EXPECT_EQ(runLcr(hw, {}).exitCode, 2) << "--freq is needed";
    hw.calls.clear();
    hw.initCode = 3;
    EXPECT_EQ(runLcr(hw, {"--freq", "1k", "--json"}).exitCode, 6);
    EXPECT_EQ(hw.calls.back(), "release()");
    hw.initCode = 0;
    hw.readCode = 1;
    EXPECT_EQ(runLcr(hw, {"--freq", "1k", "--shunt", "10", "--json"}).exitCode, 6);
}

TEST(LcrBody, Busy) {
    FakeLcrHw hw;
    hw.write("tmp/loaded_fpga.inf", "logic");
    EXPECT_EQ(runLcr(hw, {"--freq", "1k", "--json"}).exitCode, 4);
    hw.write("tmp/loaded_fpga.inf", "v0.94");
    {
        const auto held = board::SubsystemLock::take("fast_dac", "rp-generate", hw.root());
        const auto r = runLcr(hw, {"--freq", "1k", "--json"});
        EXPECT_EQ(r.exitCode, 4) << r.out;
        EXPECT_TRUE(has(r.out, "rp-generate")) << "names the holder";
    }
    EXPECT_EQ(hw.index("init()"), -1);
}

TEST(LcrBody, Examples) {
    FakeLcrHw hw;
    hw.data = sample();
    const auto ctx = board::Context::fromFacts(facts125());
    const auto l = lcrtool::makeLcr(ctx);
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(l.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return lcrtool::run(l, ctx, v, out, hw, 20ms); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 3u);
}

TEST(LcrBody, SetShuntOnly) {
    FakeLcrHw hw;
    auto r = runLcr(hw, {"--set-shunt", "10k", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(number(r.out, "shunt_ohm"), 1e4);
    EXPECT_GE(hw.index("setShunt(3)"), 0);
    EXPECT_EQ(hw.index("init()"), -1) << "no librp, no generator";
    EXPECT_EQ(hw.index("start(0)"), -1);
    EXPECT_EQ(runLcr(hw, {"--set-shunt", "auto"}).exitCode, 2) << "a relay position only";
    EXPECT_EQ(runLcr(hw, {"--set-shunt", "10", "--freq", "1k"}).exitCode, 2) << "conflict";
    hw.connected = false;
    EXPECT_EQ(runLcr(hw, {"--set-shunt", "10", "--json"}).exitCode, 6);
    hw.connected = true;
    EXPECT_EQ(runLcr(hw, {"--set-shunt", "10"}, facts4in()).exitCode, 7);
}
