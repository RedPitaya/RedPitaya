#include <gtest/gtest.h>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "daisy_body.h"
#include "daisy_spec.h"
#include "fake_rp.h"
#include "legacy.h"
#include "rp-cli/describe.h"
#include "rp-cli/lease.h"
#include "rp-cli/lint.h"
#include "rp-cli/locks.h"
#include "rp-cli/testing.h"

namespace fs = std::filesystem;
namespace board = rp::cli::board;

namespace {

enum class Model { M125_14, M125_10, M4IN };

auto facts(Model m) -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = m == Model::M125_14 ? 2 : (m == Model::M125_10 ? 0 : 13);
    f.modelName = m == Model::M125_14 ? "STEMlab 125-14 v1.1" : (m == Model::M125_10 ? "STEMlab 125-10 v1.0" : "STEMlab 125-14 4-Input");
    f.adcRateHz = 125000000;
    f.dacPresent = m != Model::M4IN;
    f.dacRateHz = f.dacPresent ? 125000000 : 0;
    f.daisyClock = m == Model::M125_14;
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

auto write(const fs::path& p, const std::string& text) -> void {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
}

struct LegacyRun {
    int code = -1;
    std::string out;
    std::string err;
};

class DaisyTool : public ::testing::Test {
   protected:
    void SetUp() override {
        fakerp::reset();
        m_dir = fs::path(::testing::TempDir()) / ("daisy_tool_" + std::to_string(::getpid()) + "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name());
        fs::remove_all(m_dir);
        // the v0.94 image loaded, no web application, no server listening
        write(m_dir / "root/tmp/loaded_fpga.inf", "v0.94");
        write(m_dir / "root/configfs/device-tree/overlays/Full/status", "applied");
        write(m_dir / "root/proc/net/tcp", "  sl  local_address rem_address   st\n");
        write(m_dir / "root/proc/net/tcp6", "  sl  local_address rem_address   st\n");
        fakerp::state().logFile = (m_dir / "calls.log").string();
        ::unsetenv(board::kLeaseTokenEnv);
    }
    void TearDown() override {
        fs::remove_all(m_dir);
        ::unsetenv(board::kLeaseTokenEnv);
    }
    auto root() const -> std::string { return (m_dir / "root").string(); }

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
            std::vector<std::string> words = {"daisy_tool"};
            words.insert(words.end(), args.begin(), args.end());
            std::vector<char*> argv;
            for (auto& w : words) {
                argv.push_back(w.data());
            }
            argv.push_back(nullptr);
            optind = 0;
            const int rc = legacyMain(static_cast<int>(words.size()), argv.data());
            std::fflush(stdout);
            std::fflush(stderr);
            ::_exit(rc);
        }
        int status = 0;
        ::waitpid(pid, &status, 0);
        return {WIFEXITED(status) ? WEXITSTATUS(status) : -1, readAll(outPath), readAll(errPath)};
    }

    auto named(const std::vector<std::string>& args, Model m = Model::M125_14) -> rp::cli::testing::RunResult {
        const auto ctx = board::Context::fromFacts(facts(m));
        const auto d = daisytool::makeDaisy(ctx);
        return rp::cli::testing::runInProcess(d.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return daisytool::run(d, ctx, v, out, root()); });
    }

    fs::path m_dir;
};

auto namedForm(std::vector<std::string> args) -> bool {
    args.insert(args.begin(), "daisy_tool");
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    return daisytool::isNamedForm(static_cast<int>(args.size()), argv.data());
}

}  // namespace

TEST(DaisySpec, TableNamesExamplesKinds) {
    for (const Model m : {Model::M125_14, Model::M125_10, Model::M4IN}) {
        const auto d = daisytool::makeDaisy(board::Context::fromFacts(facts(m)));
        EXPECT_TRUE(d.spec.validate().empty()) << d.spec.validate().front();
        const auto names = rp::cli::lintNames(d.spec);
        EXPECT_TRUE(names.empty()) << names.front();
        const auto examples = rp::cli::checkExamples(d.spec);
        EXPECT_TRUE(examples.empty()) << examples.front();
        const auto problems = rp::cli::testing::checkDescribe(rp::cli::describe(d.spec));
        EXPECT_TRUE(problems.empty()) << problems.front();
        EXPECT_EQ(d.spec.findOption("trig_sync")->kindOf(), rp::cli::Kind::Configure);
    }
    const auto r = daisytool::debounceRange(board::Context::fromFacts(facts(Model::M125_14)), false);
    ASSERT_TRUE(r);
    EXPECT_NEAR(r->max, 0xFFFFF / 125e6, 1e-12);
    EXPECT_FALSE(daisytool::debounceRange(board::Context::fromFacts(facts(Model::M4IN)), true));
}

TEST(DaisySpec, NamedForm) {
    EXPECT_FALSE(namedForm({}));
    EXPECT_FALSE(namedForm({"-e=On", "-o=On", "-t=DAC", "-a2.2"}));
    EXPECT_FALSE(namedForm({"-e", "--"}));
    EXPECT_TRUE(namedForm({"--json"}));
    EXPECT_TRUE(namedForm({"--trig-sync", "on"}));
}

TEST_F(DaisyTool, LegacyForms) {
    auto r = legacy({});
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(has(r.err, "Usage: daisy_tool -e[=State]")) << r.err;

    r = legacy({"-e", "-c", "-o", "-t", "-a", "-g"});
    EXPECT_EQ(r.code, 0) << r.err;
    EXPECT_EQ(r.out,
              "SATA daisy chain trig sync mode = 0\nSATA daisy chain clock sync mode = 0\nGPION_0 into trigger output = 0\n"
              "Trigger source mode = ADC\nExt. trigger ADC debouncer = 0.500000\nExt. trigger DAC debouncer = 500.000000\n");

    r = legacy({"-g500", "-a2.2", "-t=DAC", "-o=On", "-e=On"});
    EXPECT_EQ(r.code, 0) << r.err;
    EXPECT_EQ(r.out, "");
    const std::vector<std::string> calls = {"rp_SetEnableDaisyChainTrigSync(1)", "rp_SetDpinEnableTrigOutput(1)", "rp_SetSourceTrigOutput(DAC)",
                                            "rp_AcqSetExtTriggerDebouncerUs(2.2)", "rp_GenSetExtTriggerDebouncerUs(500)"};
    EXPECT_EQ(fakerp::loggedCalls(), calls) << "e, c, o, t, a, g in this order";
}

TEST_F(DaisyTool, LegacyErrors) {
    auto r = legacy({"-e=on"});
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(has(r.err, "Unknown state: =on\n")) << r.err;
    r = legacy({"-t=XYZ"});
    EXPECT_EQ(r.code, 1);
    r = legacy({"-a-1"});
    EXPECT_EQ(r.code, 1);
    EXPECT_TRUE(has(r.err, "Invalid value: -1\n")) << r.err;

    fakerp::state().clockSupported = false;
    r = legacy({"-c"});
    EXPECT_EQ(r.code, 255);
    EXPECT_EQ(r.err, "[Error] Can't get daisy chain clock sync mode\n");
    r = legacy({"-c=On"});
    EXPECT_EQ(r.code, 0) << "a failed set keeps exit 0, as before";
    EXPECT_EQ(r.err, "[Error] Can't enable daisy chain clock sync mode\n");

    fakerp::state().failing = {"rp_InitReset"};
    r = legacy({"-e"});
    EXPECT_EQ(r.code, 255);
    EXPECT_EQ(r.err, "Error init rp api\n");
}

TEST_F(DaisyTool, NamedRead) {
    auto r = named({"--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, R"("trig_sync":false,"clock_sync":false,"trigger_out":"off","trigger_out_source":"adc","adc_debounce_s":5e-07,"dac_debounce_s":0.0005,")")) << r.out;
    EXPECT_TRUE(has(r.out, R"("changed":[])")) << r.out;
    EXPECT_TRUE(has(r.out, R"("registers":{"ext_trigger":0,"adc_debounce":63,"dac_debounce":62500,"clock_sync_tx":false,"clock_sync_rx":false})")) << r.out;
    EXPECT_TRUE(fakerp::state().calls.empty());
    EXPECT_FALSE(fakerp::state().inited) << "librp released";

    r = named({});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, "trig_sync     off\n")) << r.out;
    EXPECT_TRUE(has(r.out, "adc_debounce  ")) << r.out;

    fakerp::state().clockSupported = false;
    r = named({"--json"}, Model::M125_10);
    EXPECT_TRUE(has(r.out, R"("clock_sync":null)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("clock_sync_tx":null,"clock_sync_rx":null)")) << r.out;
    r = named({"--json"}, Model::M4IN);
    EXPECT_TRUE(has(r.out, R"("dac_debounce_s":null)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("dac_debounce":null)")) << r.out;
    fakerp::state().clockSupported = true;
    fakerp::state().clockTx = true;  // only one half on: clock_sync false, the bits tell why
    fakerp::state().extReserved = 0x100;
    r = named({"--json"});
    EXPECT_TRUE(has(r.out, R"("clock_sync":false)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("ext_trigger":256)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("clock_sync_tx":true,"clock_sync_rx":false)")) << r.out;
    r = named({}, Model::M4IN);
    EXPECT_TRUE(has(r.out, "dac_debounce  -\n")) << r.out;
}

TEST_F(DaisyTool, NamedSet) {
    auto r = named({"--trigger-out", "dac", "--trig-sync", "on", "--adc-debounce", "2.2us", "--clock-sync", "on", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    const std::vector<std::string> calls = {"rp_SetEnableDaisyChainClockSync(1)", "rp_SetEnableDaisyChainTrigSync(1)", "rp_SetSourceTrigOutput(DAC)",
                                            "rp_SetDpinEnableTrigOutput(1)", "rp_AcqSetExtTriggerDebouncerUs(2.2)"};
    EXPECT_EQ(fakerp::state().calls, calls);
    EXPECT_TRUE(has(r.out, R"("trig_sync":true,"clock_sync":true,"trigger_out":"dac")")) << r.out;
    EXPECT_TRUE(has(r.out, R"("ext_trigger":7,"adc_debounce":275)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("changed":["clock_sync","trig_sync","trigger_out","adc_debounce"])")) << r.out;

    fakerp::state().calls.clear();
    r = named({"--trigger-out", "off", "--json"});
    EXPECT_EQ(fakerp::state().calls, std::vector<std::string>{"rp_SetDpinEnableTrigOutput(0)"}) << "the source is kept";
    EXPECT_TRUE(has(r.out, R"("trigger_out":"off","trigger_out_source":"dac")")) << r.out;

    fakerp::state().calls.clear();
    EXPECT_EQ(named({"--adc-debounce", "1s"}).exitCode, 3) << "beyond 2^20 clocks";
    EXPECT_NE(named({"--adc-debounce", "-1us"}).exitCode, 0);
    EXPECT_EQ(named({"--trigger-out", "gpio"}).exitCode, 2);
    EXPECT_EQ(named({"--trig-sync", "maybe"}).exitCode, 2);
    EXPECT_TRUE(fakerp::state().calls.empty());

    EXPECT_EQ(named({"--dac-debounce", "500us"}).exitCode, 0);
    EXPECT_EQ(fakerp::state().calls, std::vector<std::string>{"rp_GenSetExtTriggerDebouncerUs(500)"});

    fakerp::state().failing = {"rp_AcqSetExtTriggerDebouncerUs"};
    r = named({"--adc-debounce", "1us", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
}

TEST_F(DaisyTool, NamedUnsupported) {
    fakerp::state().clockSupported = false;
    auto r = named({"--clock-sync", "on", "--json"}, Model::M125_10);
    EXPECT_EQ(r.exitCode, 7) << r.out;
    EXPECT_TRUE(has(r.out, "E_UNSUPPORTED")) << r.out;
    r = named({"--dac-debounce", "1us", "--json"}, Model::M4IN);
    EXPECT_EQ(r.exitCode, 7) << r.out;
    EXPECT_EQ(named({"--trigger-out", "dac"}, Model::M4IN).exitCode, 2) << "not a choice on a model without DAC";
    EXPECT_TRUE(fakerp::state().calls.empty());
    EXPECT_EQ(named({"--trigger-out", "adc"}, Model::M4IN).exitCode, 0);
}

TEST_F(DaisyTool, NamedFpgaLeaseLocks) {
    write(m_dir / "root/tmp/loaded_fpga.inf", "logic");
    auto r = named({"--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    write(m_dir / "root/tmp/loaded_fpga.inf", "v0.94");

    const auto taken = board::takeLease("alice on host-3", "", "a test", 600, "", root());
    r = named({"--trig-sync", "on", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_TRUE(has(r.out, "alice on host-3")) << r.out;
    board::releaseLease(taken.token, root());

    {
        const auto lock = board::SubsystemLock::take("fast_dac", "generate", root());
        EXPECT_EQ(named({"--trig-sync", "on"}).exitCode, 4);
        EXPECT_EQ(named({"--adc-debounce", "1us"}).exitCode, 0) << "only fast_adc";
        EXPECT_EQ(named({}).exitCode, 0) << "reading takes no lock";
    }
    EXPECT_EQ(named({"--trig-sync", "on"}).exitCode, 0);
}

TEST_F(DaisyTool, Examples) {
    const auto ctx = board::Context::fromFacts(facts(Model::M125_14));
    const auto d = daisytool::makeDaisy(ctx);
    const auto problems = rp::cli::testing::runExamples(d.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return daisytool::run(d, ctx, v, out, root()); });
    EXPECT_TRUE(problems.empty()) << problems.front();
}
