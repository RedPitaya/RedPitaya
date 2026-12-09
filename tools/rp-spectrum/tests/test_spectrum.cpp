// The option table of rp-spectrum: valid for every model, the ranges by model, the formats.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "facts.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/parse.h"
#include "rp-cli/testing.h"
#include "spectrum_body.h"
#include "spectrum_spec.h"

using rp::cli::Exit;
namespace board = rp::cli::board;
using namespace spectest;

namespace {

struct Parsed {
    Exit code;
    rp::cli::Values values;
    std::string message;
};

auto parseArgs(const rp::cli::ToolSpec& spec, std::vector<std::string> args) -> Parsed {
    args.insert(args.begin(), "rp-spectrum");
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

TEST(SpectrumSpec, EveryModelTableIsValid) {
    for (const auto& f : {facts125(), facts65(), facts4in(), facts250()}) {
        const auto s = spectool::makeSpectrum(board::Context::fromFacts(f));
        const auto v = s.spec.validate();
        EXPECT_TRUE(v.empty()) << f.modelName << ": " << v.front();
        const auto lint = rp::cli::lintNames(s.spec);
        EXPECT_TRUE(lint.empty()) << f.modelName << ": " << lint.front();
        const auto ex = rp::cli::checkExamples(s.spec);
        EXPECT_TRUE(ex.empty()) << f.modelName << ": " << ex.front();
        EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(s.spec)).empty()) << f.modelName;
    }
}

TEST(SpectrumSpec, RangeByModel) {
    const auto s125 = spectool::makeSpectrum(board::Context::fromFacts(facts125()));
    EXPECT_EQ(parseArgs(s125.spec, {"-M", "62.5M"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(s125.spec, {"-M", "70M"}).code, Exit::Range);
    const auto s65 = spectool::makeSpectrum(board::Context::fromFacts(facts65()));
    EXPECT_EQ(parseArgs(s65.spec, {"-M", "40M"}).code, Exit::Range);
    auto p = parseArgs(s65.spec, {});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    EXPECT_DOUBLE_EQ(p.values.get<double>("max"), 31.25e6);
}

TEST(SpectrumSpec, Parse) {
    const auto s = spectool::makeSpectrum(board::Context::fromFacts(facts125()));
    auto p = parseArgs(s.spec, {"-m", "1k", "-M", "100k", "-W", "flat_top", "--json"});
    ASSERT_EQ(p.code, Exit::Ok) << p.message;
    EXPECT_DOUBLE_EQ(p.values.get<double>("min"), 1000);
    EXPECT_EQ(p.values.get<std::string>("window"), "flat_top");
    EXPECT_EQ(parseArgs(s.spec, {"-W", "nope"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(s.spec, {"-C", "-L"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(s.spec, {"--count", "0"}).code, Exit::Range);
    EXPECT_EQ(parseArgs(s.spec, {"--no-average", "--json"}).code, Exit::Ok);
    EXPECT_EQ(parseArgs(s.spec, {"-t"}).code, Exit::Param) << "no -t: rp-spectrum never resets the board";
    EXPECT_EQ(parseArgs(s.spec, {"--out", "s.bin", "--format", "bin_freq"}).code, Exit::Ok);
}

TEST(SpectrumSpec, DecimationAsTheOldTool) {
    EXPECT_EQ(spectool::decimationFor(125000000, 62.5e6f), 1u);
    EXPECT_EQ(spectool::decimationFor(125000000, 61440000.f), 1u);
    EXPECT_EQ(spectool::decimationFor(125000000, 1e6f), 2u);
    EXPECT_EQ(spectool::decimationFor(125000000, 100e3f), 39u);
    EXPECT_EQ(spectool::decimationFor(125000000, 1.f), 65536u);
}
