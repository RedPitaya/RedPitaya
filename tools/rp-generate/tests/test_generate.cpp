#include <gtest/gtest.h>

#include <unistd.h>

#include <filesystem>
#include <string>
#include <vector>

#include "gen_spec.h"
#include "gen_state.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/parse.h"
#include "rp-cli/testing.h"

namespace fs = std::filesystem;
using rp::cli::Exit;
namespace board = rp::cli::board;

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

auto facts250() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 13;
    f.modelName = "SIGNALlab 250-12 v1.2";
    f.dacRateHz = 250000000;
    f.dacOutFullScaleV = {2, 2, 0, 0};
    f.dacGainX5 = true;
    f.dacLoad50Ohm = true;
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

struct Parsed {
    Exit code;
    rp::cli::Values values;
    std::string message;
};

auto parseArgs(const rp::cli::ToolSpec& spec, std::vector<std::string> args) -> Parsed {
    args.insert(args.begin(), "generate");
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    try {
        return {Exit::Ok, rp::cli::parse(spec, static_cast<int>(args.size()), argv.data()), ""};
    } catch (const rp::cli::CliError& e) {
        return {e.error().code, {}, e.error().message};
    }
}

auto argvOf(std::vector<std::string>& args) -> std::vector<char*> {
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    return argv;
}

}  // namespace

TEST(GenerateForm, OnlyDoubleDashSelectsTheNamedForm) {
    // the production scripts: all positional, the old code runs them
    for (std::vector<std::string> a : std::vector<std::vector<std::string>>{
             {"generate", "1", "0.35", "25678901", "sine"},
             {"generate", "2", "0", "0"},
             {"generate", "1", "2", "1000", "x5", "sine"},
             {"generate", "1", "0.8", "1000", "dc", "50Ohm"},
             {"generate", "1", "1", "1000", "sine", "-c", "-d"},
             {"generate", "-h"},
             {"generate"},
             {"generate", "-1", "1", "1000"},
         }) {
        auto argv = argvOf(a);
        EXPECT_FALSE(gentool::isNamedForm(static_cast<int>(a.size()), argv.data())) << a.size() << " " << a.back();
    }
    for (std::vector<std::string> a : std::vector<std::vector<std::string>>{
             {"generate", "--help"},
             {"generate", "--status"},
             {"generate", "-c", "1", "--freq", "1k", "-a", "1"},
             {"generate", "--json"},
             {"generate", "-c", "2", "-f", "2k", "-a", "0.5"},
             {"generate", "-w", "square", "-c", "1", "-f", "1k", "-a", "1"}}) {
        auto argv = argvOf(a);
        EXPECT_TRUE(gentool::isNamedForm(static_cast<int>(a.size()), argv.data())) << a.back();
    }
}

TEST(GenerateSpec, EveryModelTableIsValid) {
    for (const auto& f : {facts125(), facts250(), facts4in()}) {
        const auto g = gentool::makeGenerate(board::Context::fromFacts(f));
        EXPECT_TRUE(g.spec.validate().empty()) << f.modelName << ": " << g.spec.validate().front();
        const auto lint = rp::cli::lintNames(g.spec);
        EXPECT_TRUE(lint.empty()) << lint.front();
        const auto examples = rp::cli::checkExamples(g.spec);
        EXPECT_TRUE(examples.empty()) << f.modelName << ": " << examples.front();
        EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(g.spec)).empty());
    }
}

TEST(GenerateSpec, RangesOfTheModel) {
    const auto g125 = gentool::makeGenerate(board::Context::fromFacts(facts125()));
    EXPECT_EQ(parseArgs(g125.spec, {"-c", "1", "-f", "62.5M", "-a", "2"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(g125.spec, {"-c", "1", "-f", "62.6M", "-a", "1"}).code, Exit::Range);
    EXPECT_EQ(parseArgs(g125.spec, {"-c", "1", "-f", "1k", "-a", "2.1"}).code, Exit::Range) << "2 Vpp on 125-14";
    EXPECT_EQ(parseArgs(g125.spec, {"-c", "3", "-f", "1k", "-a", "1"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(g125.spec, {"-c", "all", "-f", "1k", "-a", "1"}).code, Exit::Ok);
    const auto g250 = gentool::makeGenerate(board::Context::fromFacts(facts250()));
    EXPECT_EQ(parseArgs(g250.spec, {"-c", "1", "-f", "125M", "-a", "4", "--load", "50ohm", "--gain", "x5"}).code, Exit::Ok);
    const auto p = parseArgs(g250.spec, {"-c", "1", "-f", "1k", "-a", "500mVpp", "--offset", "-0.25"});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    EXPECT_DOUBLE_EQ(p.values.get<double>("amplitude"), 0.5);
    // the 4-Input has no outputs: the channel parses, the body says E_UNSUPPORTED
    const auto g4 = gentool::makeGenerate(board::Context::fromFacts(facts4in()));
    EXPECT_EQ(parseArgs(g4.spec, {"-c", "1", "-f", "1k", "-a", "1"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(g4.spec, {"--status"}).code, Exit::Ok);
    EXPECT_NE(g4.spec.descriptionText().find("no outputs"), std::string::npos);
}

TEST(GenerateSpec, OptionLinks) {
    const auto g = gentool::makeGenerate(board::Context::fromFacts(facts125()));
    EXPECT_EQ(parseArgs(g.spec, {"-c", "1", "-f", "1k", "-a", "1", "--sweep-mode", "log"}).message, "Option '--sweep-mode' needs --sweep_to");
    EXPECT_EQ(parseArgs(g.spec, {"-c", "1", "-f", "1k", "-a", "1", "--burst-period", "1ms"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(g.spec, {"-c", "1", "-f", "1k", "-a", "1", "--burst-count", "3", "--burst-period", "1ms"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(g.spec, {"-c", "1", "-f", "1k", "-a", "1", "--burst-count", "3", "--burst-period", "5s"}).code, Exit::Range);
    EXPECT_EQ(parseArgs(g.spec, {"--status", "--freq", "1k"}).code, Exit::Param) << "status takes only --channel";
    EXPECT_EQ(parseArgs(g.spec, {"--stop", "-c", "2"}).code, Exit::Ok);
}

TEST(GenerateState, WriteReadBack) {
    const std::string root = (fs::path(::testing::TempDir()) / ("gen_state_" + std::to_string(::getpid()))).string();
    fs::remove_all(root);
    EXPECT_FALSE(gentool::readState(1, root));
    gentool::ChannelState s;
    s.channel = 2;
    s.enabled = true;
    s.waveform = "sweep";
    s.frequencyHz = 1000;
    s.sweepToHz = 1e5;
    s.sweepMode = "log";
    s.amplitudeVpp = 0.35;
    s.offsetV = -0.1;
    s.load = "50ohm";
    s.burstCount = 3;
    s.burstPeriodS = 0.001;
    s.calibration = true;
    s.setBy = "generate (pid 1)\nx";
    s.setAt = 1764570000;
    ASSERT_TRUE(gentool::writeState(s, root));
    const auto r = gentool::readState(2, root);
    ASSERT_TRUE(r);
    EXPECT_TRUE(r->enabled);
    EXPECT_EQ(r->waveform.value_or(""), "sweep");
    EXPECT_EQ(r->sweepToHz.value_or(0), 1e5);
    EXPECT_DOUBLE_EQ(r->amplitudeVpp.value_or(0), 0.35);
    EXPECT_DOUBLE_EQ(r->offsetV.value_or(0), -0.1);
    EXPECT_EQ(r->burstCount.value_or(0), 3u);
    EXPECT_FALSE(r->burstRepetitions);
    EXPECT_FALSE(r->gain);
    EXPECT_EQ(r->setBy.value_or(""), "generate (pid 1) x") << "one value per line";
    EXPECT_EQ(r->setAt.value_or(0), 1764570000);
    EXPECT_FALSE(gentool::readState(1, root));
    fs::remove_all(root);
}
