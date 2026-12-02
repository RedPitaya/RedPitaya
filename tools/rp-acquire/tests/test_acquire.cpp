#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "acq_spec.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/parse.h"
#include "rp-cli/testing.h"

using rp::cli::Exit;
namespace board = rp::cli::board;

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

auto facts250() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 13;
    f.modelName = "SIGNALlab 250-12 v1.2";
    f.adcRateHz = 250000000;
    f.adcBits = 12;
    f.adcAcDc = true;
    return f;
}

auto facts4in() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 10;
    f.modelName = "STEMlab 125-14 4-Input v1.3";
    f.adcChannels = 4;
    f.adcGainLv = {1, 1, 1, 1};
    f.adcGainHv = {20, 20, 20, 20};
    f.dacPresent = false;
    f.dacChannels = 0;
    return f;
}

auto facts65() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 30;
    f.modelName = "STEMlab 65-16 TI v1.3";
    f.adcRateHz = 62500000;
    f.adcBits = 16;
    f.adcLvHv = false;
    f.adc16BitMode = false;
    return f;
}

auto named(std::vector<std::string> args) -> bool {
    args.insert(args.begin(), "acquire");
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    return acqtool::isNamedForm(static_cast<int>(args.size()), argv.data());
}

struct Parsed {
    Exit code;
    rp::cli::Values values;
    std::string message;
};

auto parseArgs(const rp::cli::ToolSpec& spec, std::vector<std::string> args) -> Parsed {
    args.insert(args.begin(), "acquire");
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

}  // namespace

TEST(AcquireForm, EveryOldFormStaysWithTheOldCode) {
    // the forms of production-scripts and regress (ADC_PARAM / ACQ_PARAM spelled out)
    const std::vector<std::vector<std::string>> old = {
        {"16384", "1024"},
        {"16384", "8", "-c"},
        {"-c", "16384", "1024"},
        {"-1", "lv", "-2", "lv", "-o", "-b", "16384", "8"},
        {"-c", "-s", "-e", "-1", "hv", "-2", "hv", "16384", "8"},
        {"-e", "-s", "-c", "-1", "hv", "-2", "hv", "-3", "hv", "-4", "hv", "16384", "8"},
        {"-d", "B", "-1", "20", "-2", "20", "-c", "16384", "8"},
        {"-d", "B", "-1", "1", "-1", "1", "-c", "16384", "8"},
        {"-r", "1000", "1024", "-d", "B", "-t", "EP", "-l", "0.5"},
        {"-t", "1P", "-l", "-0.1", "16384", "8"},
        {"-xo", "16384"},
        {"-1", "1", "-2", "1", "-o", "16384", "8"},
        {"-h"},
        {"-v"},
        {},
        // the old long options and their prefixes
        {"--offset", "100", "16384", "8"},
        {"--off=5", "16384"},
        {"--avg", "--volt", "16384"},
        {"--16bit", "--int", "--axi", "16384"},
        {"--tr_ch=1P", "--tr_level=0.1", "16384"},
        {"--gain1=hv", "16384"},
        {"--atten1=20", "16384"},
        {"--dc=B", "16384"},
        {"--equalization", "--shaping", "--bypass", "--calib", "--hk", "--debug", "--no_reg", "--hex", "16384"},
        {"--", "16384"},
    };
    for (const auto& a : old) {
        std::string line;
        for (const auto& s : a) {
            line += s + " ";
        }
        EXPECT_FALSE(named(a)) << line;
    }
}

TEST(AcquireForm, NewOptionsSelectTheNamedForm) {
    const std::vector<std::vector<std::string>> fresh = {
        {"--json"},
        {"--help"},
        {"--version"},
        {"--describe"},
        {"--samples", "1k"},
        {"-n", "100", "--decimation", "8"},
        {"-n", "20000"},
        {"--gain", "hv"},
        {"--trigger=ch1_pe", "16384"},
        {"--out", "/root/a.bin"},
        {"--timeout", "2s"},
        {"-1", "lv", "--json"},
        {"--axi", "--samples", "1M"},
        {"--pre-trigger", "100"},
        {"--bits16"},
        {"--trigger1", "ch1_pe"},
    };
    for (const auto& a : fresh) {
        EXPECT_TRUE(named(a)) << a.front();
    }
}

TEST(AcquireSpec, EveryModelTableIsValid) {
    for (const auto& f : {facts125(), facts250(), facts4in(), facts65()}) {
        const auto a = acqtool::makeAcquire(board::Context::fromFacts(f));
        EXPECT_TRUE(a.spec.validate().empty()) << f.modelName << ": " << a.spec.validate().front();
        const auto lint = rp::cli::lintNames(a.spec);
        EXPECT_TRUE(lint.empty()) << f.modelName << ": " << lint.front();
        const auto ex = rp::cli::checkExamples(a.spec);
        EXPECT_TRUE(ex.empty()) << f.modelName << ": " << ex.front();
        EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(a.spec)).empty()) << f.modelName;
    }
}

TEST(AcquireSpec, OptionsByModel) {
    const auto a125 = acqtool::makeAcquire(board::Context::fromFacts(facts125()));
    EXPECT_NE(a125.spec.findOption("gain2"), nullptr);
    EXPECT_EQ(a125.spec.findOption("coupling"), nullptr) << "no AC/DC on the 125-14";
    EXPECT_EQ(a125.spec.findOption("gain3"), nullptr);
    const auto a250 = acqtool::makeAcquire(board::Context::fromFacts(facts250()));
    EXPECT_NE(a250.spec.findOption("coupling1"), nullptr);
    const auto a4 = acqtool::makeAcquire(board::Context::fromFacts(facts4in()));
    EXPECT_NE(a4.spec.findOption("gain4"), nullptr);
    const auto t4 = acqtool::triggerChoices(board::Context::fromFacts(facts4in()));
    EXPECT_NE(std::find(t4.begin(), t4.end(), "ch4_ae"), t4.end());
    const auto a65 = acqtool::makeAcquire(board::Context::fromFacts(facts65()));
    EXPECT_EQ(a65.spec.findOption("gain"), nullptr) << "no LV/HV on the 65-16";
    EXPECT_EQ(a65.spec.findOption("bits16"), nullptr);
}

TEST(AcquireSpec, Parse) {
    const auto a = acqtool::makeAcquire(board::Context::fromFacts(facts125()));
    auto p = parseArgs(a.spec, {"-n", "1k", "--decimation", "64", "-t", "ch2_ne", "-l", "-0.1", "--timeout", "500ms", "--json"});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    EXPECT_EQ(p.values.get<uint64_t>("samples"), 1024u);
    EXPECT_EQ(p.values.get<std::string>("trigger"), "ch2_ne");
    EXPECT_DOUBLE_EQ(p.values.get<double>("level"), -0.1);
    EXPECT_EQ(parseArgs(a.spec, {"--trigger", "1P"}).code, Exit::Param) << "the old names are for the old form";
    EXPECT_EQ(parseArgs(a.spec, {"--gain", "hv", "--gain1", "lv"}).code, Exit::Param) << "--gain or --gainN";
    EXPECT_EQ(parseArgs(a.spec, {"--channel", "1", "--channel", "2"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(a.spec, {"--channel", "3"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(a.spec, {"--decimation", "70000"}).code, Exit::Range);
    EXPECT_EQ(parseArgs(a.spec, {"--sha256"}).code, Exit::Param) << "needs --out";
    // split trigger
    p = parseArgs(a.spec, {"--trigger1", "ch1_pe", "--level1", "0.2", "--trigger2", "ch2_ne"});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    EXPECT_EQ(p.values.get<std::string>("trigger2"), "ch2_ne");
    EXPECT_EQ(parseArgs(a.spec, {"--trigger1", "ch1_pe", "--trigger", "ch2_pe"}).code, Exit::Param) << "--trigger or --triggerN";
    EXPECT_EQ(parseArgs(a.spec, {"--trigger1", "ch1_pe", "--level", "0.1"}).code, Exit::Param) << "--level is of --trigger";
    EXPECT_EQ(parseArgs(a.spec, {"--level2", "0.1"}).code, Exit::Param) << "--level2 needs --trigger2";
    EXPECT_EQ(parseArgs(a.spec, {"--trigger3", "ch1_pe"}).code, Exit::Param) << "two inputs";
    p = parseArgs(a.spec, {});
    ASSERT_EQ(p.code, Exit::Ok);
    EXPECT_EQ(p.values.get<uint64_t>("samples"), 16384u);
    EXPECT_EQ(p.values.get<std::string>("trigger"), "now");
    EXPECT_TRUE(p.values.get<bool>("calibration"));
}
