#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "rp-cli/describe.h"
#include "rp-cli/help.h"
#include "rp-cli/parse.h"
#include "rp-cli/testing.h"
#include "rp-cli/units.h"

using rp::cli::Exit;
using rp::cli::Type;

TEST(Units, Si) {
    using rp::cli::parseSi;
    EXPECT_EQ(parseSi("1M"), 1e6);
    EXPECT_EQ(parseSi("2.5k"), 2500);
    EXPECT_DOUBLE_EQ(*parseSi("500m"), 0.5);
    EXPECT_DOUBLE_EQ(*parseSi("100u"), 100e-6);
    EXPECT_DOUBLE_EQ(*parseSi("100\xC2\xB5"), 100e-6);  // µ
    EXPECT_DOUBLE_EQ(*parseSi("3n"), 3e-9);
    EXPECT_EQ(parseSi("-1.5k"), -1500);
    EXPECT_EQ(parseSi("+2G"), 2e9);
    EXPECT_EQ(parseSi("1MHz", "Hz"), 1e6);
    EXPECT_DOUBLE_EQ(*parseSi("500mV", "V"), 0.5);
    EXPECT_EQ(parseSi("5V", "V"), 5);
    EXPECT_EQ(parseSi("1e6"), 1e6);
    EXPECT_EQ(parseSi("42"), 42);
    for (const char* bad : {"", "M", "1MM", "1e3k", "1 M", "1Hz", "1MHz ", "abc", "--5", "+-5", "inf", "nan", "1x", "1Mhz"}) {
        EXPECT_FALSE(parseSi(bad, bad == std::string("1Mhz") ? "Hz" : "")) << bad;
    }
    EXPECT_FALSE(parseSi("1Hz")) << "a unit only when the option has one";
}

TEST(Units, Duration) {
    using rp::cli::parseDuration;
    EXPECT_EQ(parseDuration("5"), 5);
    EXPECT_EQ(parseDuration("10s"), 10);
    EXPECT_DOUBLE_EQ(*parseDuration("500ms"), 0.5);
    EXPECT_DOUBLE_EQ(*parseDuration("250us"), 250e-6);
    EXPECT_DOUBLE_EQ(*parseDuration("10ns"), 10e-9);
    EXPECT_EQ(parseDuration("2min"), 120);
    EXPECT_EQ(parseDuration("1.5h"), 5400);
    EXPECT_TRUE(std::isinf(*parseDuration("inf", true)));
    EXPECT_FALSE(parseDuration("inf"));
    for (const char* bad : {"-1", "-1s", "5m", "5 s", "s", "", "1d", "5sec"}) {
        EXPECT_FALSE(parseDuration(bad)) << bad;  // "5m" is ambiguous: min is the minute
    }
}

TEST(Units, Size) {
    using rp::cli::parseSize;
    EXPECT_EQ(parseSize("16k"), 16384u);
    EXPECT_EQ(parseSize("16K"), 16384u);
    EXPECT_EQ(parseSize("1M"), 1048576u);
    EXPECT_EQ(parseSize("1G"), 1073741824u);
    EXPECT_EQ(parseSize("16KiB"), 16384u);
    EXPECT_EQ(parseSize("2MiB"), 2097152u);
    EXPECT_EQ(parseSize("1.5k"), 1536u);
    EXPECT_EQ(parseSize("1000"), 1000u);
    EXPECT_EQ(parseSize("16ksamples", "samples"), 16384u);
    for (const char* bad : {"-1", "1.1", "1.0001k", "1m", "1e3k", "k", "", "1 k", "1kB"}) {
        EXPECT_FALSE(parseSize(bad)) << bad;
    }
}

TEST(Units, Format) {
    using rp::cli::formatSi;
    EXPECT_EQ(formatSi(62500000), "62.5M");
    EXPECT_EQ(formatSi(62500000, "Hz"), "62.5MHz");
    EXPECT_EQ(formatSi(0.5), "500m");
    EXPECT_EQ(formatSi(86400), "86.4k");
    EXPECT_EQ(formatSi(0), "0");
    EXPECT_EQ(formatSi(1), "1");
    EXPECT_EQ(formatSi(-1.25e-6), "-1.25u");
    EXPECT_EQ(formatSi(122880000), "122.88M");
    EXPECT_EQ(formatSi(std::numeric_limits<double>::infinity()), "inf");
    EXPECT_EQ(rp::cli::formatDuration(0.5), "500ms");
    EXPECT_EQ(rp::cli::formatDuration(5), "5s");
    EXPECT_EQ(rp::cli::formatDuration(90), "1.5min");
    EXPECT_EQ(rp::cli::formatDuration(7200), "2h");
    EXPECT_EQ(rp::cli::formatDuration(std::numeric_limits<double>::infinity()), "inf");
    // the round trip of what formatSi prints
    for (const double v : {62.5e6, 0.5, 86400.0, 1.25e-6, 122.88e6}) {
        EXPECT_DOUBLE_EQ(*rp::cli::parseSi(formatSi(v)), v) << v;
    }
}

namespace {

auto genSpec() -> rp::cli::ToolSpec {
    rp::cli::ToolSpec spec("gen", "A generator");
    spec.option("freq").shortName('f').type(Type::Float).unit("Hz").range({0, 62.5e6}).help("Frequency");
    spec.option("amplitude").type(Type::Float).unit("V").range({0, 1}).help("Amplitude");
    spec.option("samples").type(Type::UInt).range({1, 16384}).help("Samples");
    spec.option("timeout").type(Type::Duration).def(std::string("5s")).range({0, 3600}).allowInfinite().help("How long to wait");
    spec.option("size").type(Type::Size).unit("samples").range({1, 16384}).help("Buffer");
    spec.option("set").type(Type::KeyValue).choices({"DIO0_P", "DIO1_P"}).repeatable().help("Pin=level");
    spec.option("burst").help("Bursts");
    spec.option("burst_count").type(Type::UInt).requiresOption("burst").help("Periods in a burst");
    spec.option("sweep").help("Sweep").conflictsWith("freq");
    spec.addStandardOptions();
    return spec;
}

struct Parsed {
    Exit code;
    rp::cli::Values values;
    rp::cli::Error error;
};

auto parseArgs(const rp::cli::ToolSpec& spec, std::vector<std::string> args) -> Parsed {
    args.insert(args.begin(), "gen");
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    try {
        return {Exit::Ok, rp::cli::parse(spec, static_cast<int>(args.size()), argv.data()), {}};
    } catch (const rp::cli::CliError& e) {
        return {e.error().code, {}, e.error()};
    }
}

}  // namespace

TEST(UnitOptions, NumbersWithSiPrefixes) {
    const auto spec = genSpec();
    EXPECT_TRUE(spec.validate().empty()) << spec.validate().front();
    auto p = parseArgs(spec, {"--freq", "1M", "--amplitude", "500mV", "--samples", "2k"});
    ASSERT_EQ(p.code, Exit::Ok) << p.error.message;
    EXPECT_EQ(p.values.get<double>("freq"), 1e6);
    EXPECT_DOUBLE_EQ(p.values.get<double>("amplitude"), 0.5);
    EXPECT_EQ(p.values.get<uint64_t>("samples"), 2000u);
    EXPECT_EQ(parseArgs(spec, {"-f", "1.5MHz"}).values.get<double>("freq"), 1.5e6);
    EXPECT_EQ(parseArgs(spec, {"-f", "1000000"}).values.get<double>("freq"), 1e6) << "the old form";
    EXPECT_EQ(parseArgs(spec, {"-f", "1e6"}).values.get<double>("freq"), 1e6);
    // range after the conversion, with what was written and what it means
    p = parseArgs(spec, {"--freq", "70M"});
    EXPECT_EQ(p.code, Exit::Range);
    EXPECT_EQ(p.error.message, "Value 70M of --freq is out of range [0..62500000]");
    EXPECT_EQ(p.error.details.at("value").asString(), "70M");
    EXPECT_EQ(p.error.details.at("parsed").asDouble(), 70e6);
    p = parseArgs(spec, {"--freq", "1Mhz"});
    EXPECT_EQ(p.code, Exit::Param);
    EXPECT_NE(p.error.message.find("expected a number (SI prefixes allowed: 1M, 2.5k, 500m, 1MHz)"), std::string::npos) << p.error.message;
    EXPECT_EQ(parseArgs(spec, {"--samples", "1.5"}).code, Exit::Param) << "an integer";
    EXPECT_EQ(parseArgs(spec, {"--samples", "1.5k"}).values.get<uint64_t>("samples"), 1500u);
    EXPECT_EQ(parseArgs(spec, {"--samples", "-1k"}).code, Exit::Param);
}

TEST(UnitOptions, DurationSizeKeyValue) {
    const auto spec = genSpec();
    auto p = parseArgs(spec, {});
    ASSERT_EQ(p.code, Exit::Ok);
    EXPECT_EQ(p.values.get<rp::cli::Duration>("timeout").value, std::chrono::seconds(5)) << "the default \"5s\"";
    p = parseArgs(spec, {"--timeout", "250ms", "--size", "16k", "--set", "dio0_p=1", "--set", "DIO1_P=0"});
    ASSERT_EQ(p.code, Exit::Ok) << p.error.message;
    EXPECT_EQ(p.values.get<rp::cli::Duration>("timeout").value, std::chrono::milliseconds(250));
    // rounded to whole nanoseconds, not cut down: 100e-6 as a double is 9.99999...e-5
    for (const char* t : {"100us", "0.0001", "1.1us", "300ms", "7ns"}) {
        const auto d = parseArgs(spec, {"--timeout", t}).values.get<rp::cli::Duration>("timeout");
        EXPECT_EQ(d.value.count(), std::llround(*rp::cli::parseDuration(t) * 1e9)) << t;
    }
    EXPECT_EQ(parseArgs(spec, {"--timeout", "100us"}).values.get<rp::cli::Duration>("timeout").value, std::chrono::microseconds(100));
    EXPECT_EQ(p.values.get<uint64_t>("size"), 16384u);
    const auto kv = p.values.getAll<rp::cli::KeyValue>("set");
    ASSERT_EQ(kv.size(), 2u);
    EXPECT_EQ(kv[0].key, "DIO0_P") << "the canonical spelling";
    EXPECT_EQ(kv[0].value, "1");
    EXPECT_EQ(kv[1].key, "DIO1_P");
    EXPECT_TRUE(parseArgs(spec, {"--timeout", "inf"}).values.get<rp::cli::Duration>("timeout").infinite);
    EXPECT_EQ(parseArgs(spec, {"--timeout", "2h"}).code, Exit::Range);
    EXPECT_EQ(parseArgs(spec, {"--timeout", "5m"}).code, Exit::Param) << "minutes are min";
    EXPECT_EQ(parseArgs(spec, {"--size", "32k"}).code, Exit::Range);
    p = parseArgs(spec, {"--set", "DIO9_P=1"});
    EXPECT_EQ(p.code, Exit::Param);
    EXPECT_NE(p.error.message.find("'DIO9_P' is not one of the keys"), std::string::npos) << p.error.message;
    EXPECT_EQ(parseArgs(spec, {"--set", "DIO0_P"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(spec, {"--set", "=1"}).code, Exit::Param);
    EXPECT_EQ(parseArgs(spec, {"--set", "DIO0_P="}).values.get<rp::cli::KeyValue>("set").value, "") << "an empty value is the tool's to judge";
}

TEST(UnitOptions, RequiresAndConflicts) {
    const auto spec = genSpec();
    auto p = parseArgs(spec, {"--burst_count", "3"});
    EXPECT_EQ(p.code, Exit::Param);
    EXPECT_EQ(p.error.message, "Option '--burst_count' needs --burst");
    EXPECT_EQ(parseArgs(spec, {"--burst_count", "3", "--burst"}).code, Exit::Ok);
    p = parseArgs(spec, {"--sweep", "-f", "1k"});
    EXPECT_EQ(p.code, Exit::Param);
    EXPECT_EQ(p.error.message, "Options '--sweep' and '-f' can not be used together");
    EXPECT_EQ(parseArgs(spec, {"--sweep"}).code, Exit::Ok);

    rp::cli::ToolSpec bad("t", "T");
    bad.option("a").help("A").requiresOption("nope");
    bad.option("b").type(Type::Int).allowInfinite().help("B");
    bad.option("c").type(Type::Duration).def(std::string("soon")).help("C");
    const auto problems = bad.validate();
    ASSERT_EQ(problems.size(), 3u);
}

TEST(UnitOptions, HelpAndDescribe) {
    const auto spec = genSpec();
    const std::string help = rp::cli::renderHelp(spec, 200);
    EXPECT_NE(help.find("--freq X"), std::string::npos);
    EXPECT_NE(help.find("Frequency [0..62.5M] (Hz)"), std::string::npos) << help;
    EXPECT_NE(help.find("Samples [1..16384]"), std::string::npos) << help;
    EXPECT_NE(help.find("--timeout TIME"), std::string::npos) << help;
    EXPECT_NE(help.find("How long to wait [0s..1h]. Default: 5s. inf: no limit"), std::string::npos) << help;
    EXPECT_NE(help.find("--set KEY=VALUE"), std::string::npos) << help;
    EXPECT_NE(help.find("Periods in a burst. Needs --burst"), std::string::npos) << help;
    EXPECT_NE(help.find("Sweep. Not with --freq"), std::string::npos) << help;
    const auto d = rp::cli::describe(spec);
    EXPECT_TRUE(rp::cli::testing::checkDescribe(d).empty()) << rp::cli::testing::checkDescribe(d).front();
    const auto& o = d.at("options");
    const auto find = [&](const std::string& name) -> const rp::cli::Json& {
        for (size_t i = 0; i < o.size(); ++i) {
            if (o.at(i).at("name").asString() == name) {
                return o.at(i);
            }
        }
        return o.at(0);
    };
    EXPECT_EQ(find("timeout").at("type").asString(), "duration");
    EXPECT_EQ(find("timeout").at("unit").asString(), "s");
    EXPECT_EQ(find("timeout").at("default").asDouble(), 5.0);
    EXPECT_TRUE(find("timeout").at("infinite").asBool());
    EXPECT_EQ(find("size").at("type").asString(), "size");
    EXPECT_EQ(find("set").at("type").asString(), "key_value");
    EXPECT_EQ(find("set").at("enum").size(), 2u);
    EXPECT_EQ(rp::cli::toString(find("burst_count").at("requires")), R"(["burst"])");
    EXPECT_EQ(rp::cli::toString(find("sweep").at("conflicts")), R"(["freq"])");
}
