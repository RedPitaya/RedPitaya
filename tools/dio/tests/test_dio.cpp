#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "dio_spec.h"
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
    f.adcChannels = 2;
    f.dacPresent = true;
    f.dacChannels = 2;
    f.gpioP = 8;
    f.gpioN = 8;
    f.slowAdcChannels = 4;
    f.slowDacChannels = 4;
    f.slowDacFullScaleV = {1.8f, 1.8f, 1.8f, 1.8f};
    return f;
}

auto facts4in() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 10;
    f.modelName = "STEMlab 125-14 4-Input v1.3";
    f.gpioP = 10;
    f.gpioN = 10;
    return f;
}

struct Parsed {
    Exit code;
    rp::cli::Values values;
    std::string message;
};

auto parseArgs(const rp::cli::ToolSpec& spec, std::vector<std::string> args) -> Parsed {
    args.insert(args.begin(), "dio");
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

TEST(DioPins, Names) {
    EXPECT_EQ(diotool::dpinOf("LED0"), 0);
    EXPECT_EQ(diotool::dpinOf("LED7"), 7);
    EXPECT_EQ(diotool::dpinOf("DIO0_P"), 8);
    EXPECT_EQ(diotool::dpinOf("DIO10_P"), 18);
    EXPECT_EQ(diotool::dpinOf("DIO0_N"), 19);
    EXPECT_EQ(diotool::dpinOf("DIO10_N"), 29);
    for (const char* bad : {"LED8", "DIO11_P", "DIO_P", "DIO1", "DIO1_X", "AIN0", "dio1_p"}) {
        EXPECT_FALSE(diotool::dpinOf(bad)) << bad;
    }
    const auto pins = diotool::digitalPins(board::Context::fromFacts(facts125()));
    ASSERT_EQ(pins.size(), 8u + 8 + 8);
    EXPECT_EQ(pins[8], "DIO0_P");
    EXPECT_EQ(pins.back(), "DIO7_N");
    EXPECT_EQ(diotool::digitalPins(board::Context::fromFacts(facts4in())).back(), "DIO9_N");
    for (const auto& p : pins) {
        EXPECT_TRUE(diotool::dpinOf(p)) << p;
    }
    EXPECT_EQ(diotool::analogOutputs(board::Context::fromFacts(facts125())).back(), "AOUT3");
}

TEST(DioSpec, EveryModelTableIsValid) {
    for (const auto& f : {facts125(), facts4in()}) {
        const auto d = diotool::makeDio(board::Context::fromFacts(f));
        EXPECT_TRUE(d.spec.validate().empty()) << f.modelName << ": " << d.spec.validate().front();
        const auto lint = rp::cli::lintNames(d.spec);
        EXPECT_TRUE(lint.empty()) << f.modelName << ": " << lint.front();
        const auto ex = rp::cli::checkExamples(d.spec);
        EXPECT_TRUE(ex.empty()) << f.modelName << ": " << ex.front();
        EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(d.spec)).empty()) << f.modelName;
    }
}

TEST(DioSpec, Parse) {
    const auto d = diotool::makeDio(board::Context::fromFacts(facts125()));
    auto p = parseArgs(d.spec, {});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    EXPECT_EQ(p.values.action(), "get");
    p = parseArgs(d.spec, {"--set", "dio0_n=1", "LED1=0"});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    const auto kv = p.values.getAll<rp::cli::KeyValue>("pin");
    ASSERT_EQ(kv.size(), 2u);
    EXPECT_EQ(kv[0].key, "DIO0_N") << "the canonical spelling";
    EXPECT_EQ(parseArgs(d.spec, {"--set", "DIO9_P=1"}).code, Exit::Param) << "8 pins on the 125-14";
    p = parseArgs(d.spec, {"--pulse", "DIO2_N", "--width", "5ms", "--count", "3", "--period", "20ms"});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    EXPECT_EQ(p.values.get<uint64_t>("count"), 3u);
    EXPECT_EQ(parseArgs(d.spec, {"--pulse", "DIO2_N", "--duration", "1s"}).code, Exit::Param) << "--duration is of watch";
    EXPECT_EQ(parseArgs(d.spec, {"--wait", "DIO0_P=1", "--timeout", "2s"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(d.spec, {"--watch", "DIO0_P", "DIO1_P", "--duration", "200ms"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(d.spec, {"--ain", "AIN2"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(d.spec, {"--aout", "AOUT1=1.2"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(d.spec, {"--aout", "AOUT4=1"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(d.spec, {"--reset", "--width", "1ms"}).code, Exit::Param) << "reset takes no options";
}
