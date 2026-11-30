#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <string>
#include <vector>

#include "rp-cli/parse.h"

using namespace rp::cli;

namespace {

auto fuzzSpec() -> ToolSpec {
    ToolSpec s("fuzz", "Fuzz target");
    s.option("size").shortName('s').type(Type::UInt).range({1, 16384}).positional(0).help("Size");
    s.option("level").shortName('l').type(Type::Float).range({-1, 1}).def(0.0).help("Level");
    s.option("offset").type(Type::Int).range({-100, 100}).help("Offset");
    s.option("mode").shortName('m').type(Type::Enum).choices({"fast", "slow"}).help("Mode");
    s.option("on").shortName('e').type(Type::Bool).attachedValue().help("On");
    s.option("name").type(Type::String).repeatable().help("Name");
    s.option("hex").shortName('x').help("Hex");
    s.action("print").alias("-p").alias("--print").help("Print").isDefault();
    s.action("all").alias("-pa").help("All");
    s.action("value").alias("-v").arg("key", Type::Enum, "Key").argChoices({"a", "b"}).help("Value");
    s.action("write").alias("-w").arg("key", Type::String, "Key").arg("value", Type::Int, "Value").argRange({0, 10}).help("Write");
    s.addStandardOptions();
    return s;
}

// Tokens that hit the edges of the grammar.
const std::vector<std::string> kTokens = {"-p",
                                          "-pa",
                                          "-pz",
                                          "--print",
                                          "-v",
                                          "-w",
                                          "a",
                                          "b",
                                          "c",
                                          "--",
                                          "-",
                                          "---",
                                          "--=",
                                          "=",
                                          "-s",
                                          "-s=5",
                                          "-s5",
                                          "--size",
                                          "--size=",
                                          "--size=0",
                                          "--size=16384",
                                          "--size=16385",
                                          "--siz",
                                          "-l",
                                          "-l=-0.5",
                                          "-0.5",
                                          "-1",
                                          "-1e9",
                                          "1e9",
                                          "nan",
                                          "inf",
                                          "+-1",
                                          "--level",
                                          "--level=x",
                                          "--offset",
                                          "--offset=-100",
                                          "--offset=-101",
                                          "0x10",
                                          "-0x10",
                                          "18446744073709551616",
                                          "-m",
                                          "fast",
                                          "FAST",
                                          "fst",
                                          "--mode=slow",
                                          "-e",
                                          "-e0",
                                          "-e1",
                                          "-e=yes",
                                          "-emaybe",
                                          "--on",
                                          "--no-on",
                                          "--no-on=1",
                                          "--on=off",
                                          "--name",
                                          "--name=",
                                          "x y",
                                          "",
                                          "-x",
                                          "-xx",
                                          "--hex=1",
                                          "--no-hex",
                                          "-h",
                                          "--help",
                                          "--version",
                                          "--json",
                                          "--quiet",
                                          "--verbose",
                                          "-q",
                                          "100",
                                          "5",
                                          "\xff\xfe",
                                          "-\xc3\xa9",
                                          "--\xc3\xa9"};

}  // namespace

TEST(ParseFuzz, OnlyParamOrRangeErrorsAndValidValues) {
    const ToolSpec spec = fuzzSpec();
    ASSERT_TRUE(spec.validate().empty());
    std::mt19937 rng(20261130);
    std::uniform_int_distribution<size_t> pick(0, kTokens.size() - 1);
    std::uniform_int_distribution<int> length(0, 6);
    int parsed = 0;
    int rejected = 0;
    for (int run = 0; run < 30000; ++run) {
        std::vector<std::string> storage{"fuzz"};
        const int n = length(rng);
        for (int i = 0; i < n; ++i) {
            storage.push_back(kTokens[pick(rng)]);
        }
        std::vector<char*> argv;
        for (auto& s : storage) {
            argv.push_back(s.data());
        }
        argv.push_back(nullptr);
        std::string line;
        for (size_t i = 1; i < storage.size(); ++i) {
            line += "[" + storage[i] + "]";
        }
        try {
            const Values v = parse(spec, static_cast<int>(storage.size()), argv.data());
            ++parsed;
            // every value that came through fits its option
            if (v.has("size")) {
                const auto size = v.get<uint64_t>("size");
                EXPECT_TRUE(size >= 1 && size <= 16384) << line;
            }
            if (v.has("level")) {
                const double level = v.get<double>("level");
                EXPECT_TRUE(std::isfinite(level) && level >= -1 && level <= 1) << line;
            }
            if (v.has("offset")) {
                const auto offset = v.get<int64_t>("offset");
                EXPECT_TRUE(offset >= -100 && offset <= 100) << line;
            }
            if (v.has("mode")) {
                const auto mode = v.get<std::string>("mode");
                EXPECT_TRUE(mode == "fast" || mode == "slow") << line;
            }
            if (v.action() == "write") {
                const auto value = v.get<int64_t>("value");
                EXPECT_TRUE(value >= 0 && value <= 10) << line;
            }
            EXPECT_TRUE(v.action() == "print" || v.action() == "all" || v.action() == "value" || v.action() == "write") << line;
        } catch (const CliError& e) {
            ++rejected;
            EXPECT_TRUE(e.error().code == Exit::Param || e.error().code == Exit::Range) << line << " -> " << exitName(e.error().code);
            EXPECT_FALSE(e.error().message.empty()) << line;
            EXPECT_TRUE(e.error().details.isObject()) << line;
        } catch (const std::exception& e) {
            ADD_FAILURE() << line << " -> " << e.what();
        }
    }
    // both outcomes are exercised
    EXPECT_GT(parsed, 1000);
    EXPECT_GT(rejected, 1000);
}
