#include <gtest/gtest.h>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "fake_hw.h"
#include "led_body.h"
#include "led_spec.h"
#include "legacy.h"
#include "rp-cli/describe.h"
#include "rp-cli/lease.h"
#include "rp-cli/lint.h"
#include "rp-cli/locks.h"
#include "rp-cli/testing.h"

namespace fs = std::filesystem;
namespace board = rp::cli::board;

namespace {

auto facts(bool e3) -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = e3 ? 21 : 2;
    f.modelName = e3 ? "STEMlab 125-14 Pro v2.0" : "STEMlab 125-14 v1.1";
    f.e3 = e3;
    return f;
}

auto has(const std::string& text, const std::string& part) -> bool {
    return text.find(part) != std::string::npos;
}

auto readAll(const std::string& path) -> std::string {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

struct LegacyRun {
    int code = -1;
    std::string out;
    std::string err;
};

class LedControl : public ::testing::Test {
   protected:
    void SetUp() override {
        fakehw::reset();
        m_dir = fs::path(::testing::TempDir()) / ("led_control_" + std::to_string(::getpid()) + "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(m_dir);
        fs::create_directories(m_dir / "root");
        fakehw::state().logFile = (m_dir / "calls.log").string();
        ::unsetenv(board::kLeaseTokenEnv);
    }
    void TearDown() override {
        fs::remove_all(m_dir);
        ::unsetenv(board::kLeaseTokenEnv);
    }
    auto root() const -> std::string { return (m_dir / "root").string(); }

    // The old form, in a child process: it may call exit(); the setters it calls go to the log file.
    auto legacy(const std::vector<std::string>& args) -> LegacyRun {
        const std::string outPath = (m_dir / "out").string();
        const std::string errPath = (m_dir / "err").string();
        std::fflush(stdout);
        std::fflush(stderr);
        const pid_t pid = ::fork();
        if (pid == 0) {
            const int o = ::open(outPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            const int e = ::open(errPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
            ::dup2(o, 1);
            ::dup2(e, 2);
            std::vector<std::string> words = {"led_control"};
            words.insert(words.end(), args.begin(), args.end());
            std::vector<char*> argv;
            for (auto& w : words) {
                argv.push_back(w.data());
            }
            argv.push_back(nullptr);
            optind = 0;  // a fresh getopt
            const int rc = legacyMain(static_cast<int>(words.size()), argv.data());
            std::fflush(stdout);
            std::fflush(stderr);
            ::_exit(rc);
        }
        int status = 0;
        ::waitpid(pid, &status, 0);
        return {WIFEXITED(status) ? WEXITSTATUS(status) : -1, readAll(outPath), readAll(errPath)};
    }

    auto named(const std::vector<std::string>& args, bool e3 = false) -> rp::cli::testing::RunResult {
        const auto ctx = board::Context::fromFacts(facts(e3));
        const auto l = ledtool::makeLedControl();
        return rp::cli::testing::runInProcess(l.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return ledtool::run(l, ctx, v, out, root()); });
    }

    fs::path m_dir;
};

auto namedForm(std::vector<std::string> args) -> bool {
    args.insert(args.begin(), "led_control");
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    return ledtool::isNamedForm(static_cast<int>(args.size()), argv.data());
}

}  // namespace

TEST(LedSpec, TableNamesExamplesKinds) {
    const auto l = ledtool::makeLedControl();
    EXPECT_TRUE(l.spec.validate().empty()) << l.spec.validate().front();
    const auto names = rp::cli::lintNames(l.spec);
    EXPECT_TRUE(names.empty()) << names.front();
    const auto examples = rp::cli::checkExamples(l.spec);
    EXPECT_TRUE(examples.empty()) << examples.front();
    const auto d = rp::cli::testing::checkDescribe(rp::cli::describe(l.spec));
    EXPECT_TRUE(d.empty()) << d.front();
    EXPECT_EQ(l.spec.findAction("get")->kindOf(), rp::cli::Kind::Read);
    EXPECT_EQ(l.spec.findAction("set")->kindOf(), rp::cli::Kind::Configure);
    EXPECT_EQ(l.spec.findOption("force")->kindOf(), rp::cli::Kind::Destructive) << "it reboots an E3 board";
}

TEST(LedSpec, NamedForm) {
    EXPECT_FALSE(namedForm({}));
    EXPECT_FALSE(namedForm({"-z"}));
    EXPECT_FALSE(namedForm({"-y=Off", "-r=Off", "-e=Off"}));
    EXPECT_FALSE(namedForm({"-y", "--"})) << "-- alone ends the options of getopt";
    EXPECT_TRUE(namedForm({"--json"}));
    EXPECT_TRUE(namedForm({"--set", "HB=on"}));
    EXPECT_TRUE(namedForm({"-z", "--json"})) << "the named form then rejects -z";
}

// The old form: the forms the OS, nginx and the production scripts use, byte for byte.
TEST_F(LedControl, LegacyForms) {
    auto r = legacy({});
    EXPECT_EQ(r.code, 1);
    EXPECT_EQ(r.out, "");
    EXPECT_TRUE(has(r.err, "Usage: led_control -y[=State] | -r[=State] [-f] | -e[=State]")) << r.err;

    r = legacy({"-z"});
    EXPECT_EQ(r.code, 0);
    EXPECT_EQ(r.out, "1");
    fakehw::state().hb = false;
    EXPECT_EQ(legacy({"-z"}).out, "2");
    fakehw::state().mmc = false;
    fakehw::state().eth = false;
    EXPECT_EQ(legacy({"-z"}).out, "0");

    r = legacy({"-y", "-r", "-e"});
    EXPECT_EQ(r.code, 0);
    EXPECT_EQ(r.out, "MMC LED state = 0\nHEARBEAT LED state = 0\nEthernet LED state = 0\n");
    EXPECT_EQ(r.err, "");

    r = legacy({"-y=Off", "-r=Off", "-e=Off"});
    EXPECT_EQ(r.code, 0);
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(r.err, "");
    r = legacy({"-y=On", "-e=On", "-r=On"});
    EXPECT_EQ(r.code, 0);
    const std::vector<std::string> calls = {"rp_SetLEDMMCState(0)", "rp_SetLEDHeartBeatState(0)", "rp_SetLEDEthState(0)",
                                            "rp_SetLEDMMCState(1)", "rp_SetLEDHeartBeatState(1)", "rp_SetLEDEthState(1)"};
    EXPECT_EQ(fakehw::loggedCalls(), calls) << "y, r, e in this order whatever the order of the arguments";
}

TEST_F(LedControl, LegacyErrors) {
    auto r = legacy({"-yOn"});
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(has(r.err, "Unknown state: On\n")) << r.err;
    r = legacy({"-y=on"});
    EXPECT_EQ(r.code, 1) << "the old form is case-sensitive";
    r = legacy({"-y=Onwards"});
    EXPECT_EQ(r.code, 0) << "only the prefix is compared";
    EXPECT_EQ(fakehw::loggedCalls(), std::vector<std::string>{"rp_SetLEDMMCState(1)"});

    fakehw::state().failing = {"rp_GetLEDHeartBeatState"};
    r = legacy({"-r"});
    EXPECT_EQ(r.code, 255);
    EXPECT_EQ(r.err, "[Error] Can't get red led state\n");
    fakehw::state().failing = {"rp_SetLEDEthState"};
    r = legacy({"-e=Off"});
    EXPECT_EQ(r.code, 0) << "a failed set keeps exit 0, as before";
    EXPECT_EQ(r.err, "[Error] Can't set ethernet led state\n");

    // --json is not an old option: getopt took it for a cluster of unknown letters
    fakehw::state().failing.clear();
    r = legacy({"-x"});
    EXPECT_EQ(r.code, 0);
    EXPECT_TRUE(has(r.err, "invalid option")) << r.err;
}

TEST_F(LedControl, LegacyE3Guard) {
    fakehw::state().e3Present = true;
    fakehw::state().e3Module = true;
    auto r = legacy({"-y=Off", "-r=Off", "-e=Off"});
    EXPECT_EQ(r.code, 255);
    EXPECT_EQ(r.err,
              "[Error] The extension module resets the board when the heartbeat stops. The red LED stays on. Use -f to turn it off anyway.\n");
    EXPECT_EQ(fakehw::loggedCalls(), std::vector<std::string>{"rp_SetLEDMMCState(0)"}) << "-e is not reached";
    std::filesystem::remove(fakehw::state().logFile);
    r = legacy({"-r=Off", "-f"});
    EXPECT_EQ(r.code, 0);
    EXPECT_EQ(r.err, "[WARNING] Turning off the red LED, the board will reboot.\n");
    EXPECT_EQ(fakehw::loggedCalls(), std::vector<std::string>{"rp_SetLEDHeartBeatState(0)"});
}

TEST_F(LedControl, NamedGet) {
    fakehw::state().hb = false;
    auto r = named({"--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, R"("leds":[{"name":"MMC","enabled":true},{"name":"HB","enabled":false},{"name":"ETH","enabled":true}])")) << r.out;
    r = named({"--get"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "MMC on\nHB  off\nETH on\n");
    r = named({"--get", "eth", "--json"});
    EXPECT_TRUE(has(r.out, R"("leds":[{"name":"ETH","enabled":true}])")) << r.out;
    EXPECT_TRUE(fakehw::state().calls.empty()) << "reading sets nothing";

    fakehw::state().failing = {"rp_GetLEDEthState"};
    r = named({"--json"});
    EXPECT_EQ(r.exitCode, 6);
    EXPECT_TRUE(has(r.out, R"("name":"E_HW")")) << r.out;
    EXPECT_TRUE(has(r.out, R"("call":"rp_GetLEDEthState")")) << r.out;
}

TEST_F(LedControl, NamedSet) {
    auto r = named({"--set", "mmc=off", "ETH=0", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, R"("leds":[{"name":"MMC","enabled":false},{"name":"ETH","enabled":false}])")) << r.out;
    EXPECT_EQ(fakehw::state().calls, (std::vector<std::string>{"rp_SetLEDMMCState(0)", "rp_SetLEDEthState(0)"}));
    r = named({"--set", "HB=Off"});
    EXPECT_EQ(r.exitCode, 0) << r.err;
    EXPECT_EQ(r.out, "HB  off\n");

    fakehw::state().calls.clear();
    EXPECT_EQ(named({"--set", "HB=dark"}).exitCode, 2);
    EXPECT_EQ(named({"--set", "HB=on", "hb=off"}).exitCode, 2);
    EXPECT_EQ(named({"--set", "LED3=on"}).exitCode, 2) << "the user LEDs are dio's";
    EXPECT_EQ(named({"--set"}).exitCode, 2);
    EXPECT_EQ(named({"--get", "--force"}).exitCode, 2) << "--force is of --set";
    EXPECT_TRUE(fakehw::state().calls.empty()) << "nothing set after an error of the command line";

    fakehw::state().failing = {"rp_SetLEDHeartBeatState"};
    r = named({"--set", "HB=on", "--json"});
    EXPECT_EQ(r.exitCode, 6);
    EXPECT_TRUE(has(r.out, R"("call":"rp_SetLEDHeartBeatState")")) << r.out;
}

TEST_F(LedControl, NamedE3Guard) {
    fakehw::state().e3Module = true;
    auto r = named({"--set", "HB=off", "--json"}, false);
    EXPECT_EQ(r.exitCode, 0) << "a model without E3: the probe is not asked";

    fakehw::reset();
    fakehw::state().e3Module = true;
    r = named({"--set", "MMC=off", "HB=off", "--json"}, true);
    EXPECT_EQ(r.exitCode, 2) << r.out;
    EXPECT_TRUE(has(r.out, R"("e3_module":true)")) << r.out;
    EXPECT_TRUE(fakehw::state().calls.empty()) << "checked before anything is set: " << fakehw::state().calls.front();
    EXPECT_EQ(named({"--set", "HB=on"}, true).exitCode, 0);

    fakehw::state().calls.clear();
    r = named({"--set", "HB=off", "--force", "--json"}, true);
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, "the board reboots")) << r.out;
    EXPECT_EQ(fakehw::state().calls, std::vector<std::string>{"rp_SetLEDHeartBeatState(0)"});
}

TEST_F(LedControl, NamedLeaseAndLock) {
    const auto taken = board::takeLease("alice on host-3", "", "a test", 600, "", root());
    auto r = named({"--set", "ETH=off", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_TRUE(has(r.out, "alice on host-3")) << r.out;
    EXPECT_EQ(named({"--json"}).exitCode, 0) << "reading is not stopped by a lease";
    ::setenv(board::kLeaseTokenEnv, taken.token.c_str(), 1);
    EXPECT_EQ(named({"--set", "ETH=off"}).exitCode, 0) << "the owner's own lease";
    ::unsetenv(board::kLeaseTokenEnv);
    board::releaseLease(taken.token, root());

    {
        const auto lock = board::SubsystemLock::take("dio", "dio", root());
        r = named({"--set", "ETH=on", "--json"});
        EXPECT_EQ(r.exitCode, 4) << r.out;
        EXPECT_EQ(named({"--get"}).exitCode, 0) << "reading takes no lock";
    }
    EXPECT_EQ(named({"--set", "ETH=on"}).exitCode, 0) << "the lock is free again";
}

TEST_F(LedControl, Examples) {
    const auto ctx = board::Context::fromFacts(facts(false));
    const auto l = ledtool::makeLedControl();
    const auto problems = rp::cli::testing::runExamples(l.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return ledtool::run(l, ctx, v, out, root()); });
    EXPECT_TRUE(problems.empty()) << problems.front();
}
