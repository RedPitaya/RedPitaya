#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "rp-cli/describe.h"
#include "rp-cli/parse.h"
#include "rp-cli/testing.h"

using namespace rp::cli;

namespace {

// Parses args (without the program name).
auto parseArgs(const ToolSpec& spec, std::vector<std::string> args) -> Values {
    std::vector<std::string> storage{"tool"};
    storage.insert(storage.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& s : storage) {
        argv.push_back(s.data());
    }
    argv.push_back(nullptr);
    return parse(spec, static_cast<int>(storage.size()), argv.data());
}

// The error a parse throws; Exit::Ok if it does not throw.
auto parseError(const ToolSpec& spec, std::vector<std::string> args) -> Error {
    try {
        parseArgs(spec, std::move(args));
    } catch (const CliError& e) {
        return e.error();
    }
    return Error{Exit::Ok, "", "", Json::object()};
}

// The forms of profiles: single-dash actions with arguments, prefix-free.
auto profilesLike() -> ToolSpec {
    ToolSpec s("profiles", "Profiles");
    s.action("print").alias("-p").alias("--print").help("Profile").isDefault();
    s.action("print_all").alias("-pa").help("All");
    s.action("fpga").alias("-f").help("FPGA");
    s.action("value").alias("-v").arg("key", Type::Enum, "Key").argChoices({"osc_rate", "fast_adc_bits", "e3"}).help("Value");
    s.action("write").alias("-w").arg("key", Type::Enum, "Key").argChoices({"fast_adc_rate"}).arg("value", Type::Int, "Value").kind(Kind::Destructive).help("Write");
    s.action("table").alias("-t").arg("keys", Type::String, "Keys").help("Table");
    s.addStandardOptions();
    return s;
}

// The forms of acquire: getopt-style options and positional SIZE DEC.
auto acquireLike() -> ToolSpec {
    ToolSpec s("acquire", "Acquire");
    s.option("size").type(Type::UInt).range({1, 16384}).positional(0).required().help("Samples");
    s.option("dec").type(Type::UInt).range({1, 65536}).def(uint64_t{1}).positional(1).help("Decimation");
    s.option("tr_ch").shortName('t').type(Type::Enum).choices({"1P", "1N", "2P", "2N", "EP", "EN"}).help("Trigger");
    s.option("tr_level").shortName('l').type(Type::Float).range({-20, 20}).def(0.0).help("Level");
    s.option("hex").shortName('x').help("Hex");
    s.option("volt").shortName('o').help("Volts");
    s.option("atten").type(Type::UInt).repeatable().help("Attenuator");
    s.option("dc").type(Type::Bool).help("DC mode");
    s.addStandardOptions();
    return s;
}

// The forms of monitor: a positional address with optional arguments, single-dash long actions.
auto monitorLike() -> ToolSpec {
    ToolSpec s("monitor", "Monitor");
    s.option("address").type(Type::UInt).positional(0).help("Address");
    s.option("count").type(Type::UInt).positional(1).help("Count");
    s.action("sdac").alias("-sdac").arg("ao0", Type::Float, "AO0").arg("ao1", Type::Float, "AO1").arg("ao2", Type::Float, "AO2").arg("ao3", Type::Float, "AO3").help("Slow DAC");
    s.action("ams_graph").alias("-ams_graph").help("Graph");
    s.action("ams").alias("-ams").help("AMS");
    s.addStandardOptions();
    return s;
}

// The forms of daisy_tool / led_control: "-e[=State]", "-a[1.0]".
auto daisyLike() -> ToolSpec {
    ToolSpec s("daisy_tool", "Daisy");
    s.option("enable").shortName('e').type(Type::Bool).attachedValue().help("Enable");
    s.option("debounce").shortName('a').type(Type::Float).attachedValue().range({0, 1e6}).help("Debounce");
    s.addStandardOptions();
    return s;
}

// The forms of generate: a row of positionals, some optional.
auto generateLike() -> ToolSpec {
    ToolSpec s("generate", "Generate");
    s.option("ch").type(Type::UInt).range({1, 2}).positional(0).required().help("Channel");
    s.option("amp").type(Type::Float).range({0, 2}).positional(1).required().help("Vpp");
    s.option("freq").type(Type::Float).range({0, 50e6}).positional(2).required().help("Hz");
    s.option("type").type(Type::Enum).choices({"sine", "sqr", "tri"}).def(std::string("sine")).positional(3).help("Waveform");
    s.option("calib_off").shortName('c').help("No calibration");
    s.addStandardOptions();
    return s;
}

}  // namespace

TEST(Parse, ActionsWithArguments) {
    const auto spec = profilesLike();
    auto v = parseArgs(spec, {"-v", "fast_adc_bits"});
    EXPECT_EQ(v.action(), "value");
    EXPECT_EQ(v.actionForm(), "-v");
    EXPECT_EQ(v.get<std::string>("key"), "fast_adc_bits");
    v = parseArgs(spec, {"-w", "fast_adc_rate", "100000000"});
    EXPECT_EQ(v.action(), "write");
    EXPECT_EQ(v.get<int64_t>("value"), 100000000);
    EXPECT_EQ(parseArgs(spec, {"-t", "fast,board"}).get<std::string>("keys"), "fast,board");
}

TEST(Parse, SingleDashLongFormsBeforeShortOptions) {
    const auto spec = profilesLike();
    EXPECT_EQ(parseArgs(spec, {"-pa"}).action(), "print_all");
    EXPECT_EQ(parseArgs(spec, {"-p"}).action(), "print");
    EXPECT_EQ(parseArgs(spec, {"--print"}).action(), "print");
}

TEST(Parse, DefaultAction) {
    const auto v = parseArgs(profilesLike(), {});
    EXPECT_EQ(v.action(), "print");
    EXPECT_EQ(v.actionForm(), "");
}

TEST(Parse, NoPrefixMatching) {
    for (const char* form : {"-pxyz", "-file", "-px"}) {
        const Error e = parseError(profilesLike(), {form});
        EXPECT_EQ(e.code, Exit::Param) << form;
    }
    const Error e = parseError(profilesLike(), {"--prnt"});
    EXPECT_EQ(e.details.at("suggestion").asString(), "--print");
}

TEST(Parse, TwoActions) {
    const Error e = parseError(profilesLike(), {"-p", "-f"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_NE(e.message.find("Only one action"), std::string::npos);
}

TEST(Parse, ActionArgumentErrors) {
    Error e = parseError(profilesLike(), {"-v"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_EQ(e.details.at("argument").asString(), "key");
    e = parseError(profilesLike(), {"-v", "fast_adc_bit"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_EQ(e.details.at("suggestion").asString(), "fast_adc_bits");
    EXPECT_EQ(e.details.at("choices").size(), 3u);
    e = parseError(profilesLike(), {"-w", "fast_adc_rate", "abc"});  // the old tool crashed in std::stoi
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_EQ(e.details.at("expected").asString(), "int");
    e = parseError(profilesLike(), {"-f", "extra"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_NE(e.message.find("Unexpected argument 'extra'"), std::string::npos);
}

TEST(Parse, EnumIsCaseInsensitiveAndCanonical) {
    EXPECT_EQ(parseArgs(profilesLike(), {"-v", "E3"}).get<std::string>("key"), "e3");
    EXPECT_EQ(parseArgs(acquireLike(), {"-t", "1p", "100"}).get<std::string>("tr_ch"), "1P");
}

TEST(Parse, GetoptStyle) {
    const auto spec = acquireLike();
    auto v = parseArgs(spec, {"-t", "1P", "-l", "-0.5", "-x", "1024", "8"});
    EXPECT_EQ(v.get<std::string>("tr_ch"), "1P");
    EXPECT_DOUBLE_EQ(v.get<double>("tr_level"), -0.5);
    EXPECT_TRUE(v.get<bool>("hex"));
    EXPECT_EQ(v.get<uint32_t>("size"), 1024u);
    EXPECT_EQ(v.get<uint32_t>("dec"), 8u);
    v = parseArgs(spec, {"--tr_ch=2N", "--tr_level", "0.25", "--size=10"});
    EXPECT_EQ(v.get<std::string>("tr_ch"), "2N");
    EXPECT_DOUBLE_EQ(v.get<double>("tr_level"), 0.25);
    EXPECT_EQ(v.get<int>("size"), 10);
    v = parseArgs(spec, {"-t=EP", "5"});
    EXPECT_EQ(v.get<std::string>("tr_ch"), "EP");
}

TEST(Parse, Defaults) {
    const auto v = parseArgs(acquireLike(), {"100"});
    EXPECT_TRUE(v.has("dec"));
    EXPECT_FALSE(v.isExplicit("dec"));
    EXPECT_EQ(v.get<int>("dec"), 1);
    EXPECT_FALSE(v.has("tr_ch"));
    EXPECT_EQ(v.getOr<std::string>("tr_ch", "none"), "none");
    EXPECT_FALSE(v.has("json"));  // standard options have no default value
}

TEST(Parse, Bool) {
    const auto spec = acquireLike();
    EXPECT_TRUE(parseArgs(spec, {"--dc", "1"}).get<bool>("dc"));  // "--dc" alone; "1" is SIZE
    EXPECT_EQ(parseArgs(spec, {"--dc", "1"}).get<int>("size"), 1);
    EXPECT_FALSE(parseArgs(spec, {"--no-dc", "1"}).get<bool>("dc"));
    EXPECT_FALSE(parseArgs(spec, {"--dc=off", "1"}).get<bool>("dc"));
    EXPECT_TRUE(parseArgs(spec, {"--dc=YES", "1"}).get<bool>("dc"));
    EXPECT_EQ(parseError(spec, {"--dc=maybe", "1"}).code, Exit::Param);
    EXPECT_EQ(parseError(spec, {"--no-dc=1", "1"}).code, Exit::Param);
    EXPECT_EQ(parseError(spec, {"--no-hex", "1"}).code, Exit::Param);  // a flag has no --no- form
}

TEST(Parse, LongAliasWithValue) {
    // "--NAME=VALUE" and "--no-NAME" by a long alias too, not only by the name
    ToolSpec s("t", "T");
    s.option("code_low").alias("--code-low").type(Type::Int).range({-8192, 8191}).help("Code");
    s.option("safe_on_error").alias("--safe-on-error").type(Type::Bool).help("Safe");
    s.addStandardOptions();
    EXPECT_EQ(parseArgs(s, {"--code-low=-2000"}).get<int>("code_low"), -2000);
    EXPECT_EQ(parseArgs(s, {"--code-low", "-2000"}).get<int>("code_low"), -2000);
    EXPECT_EQ(parseArgs(s, {"--code_low=100"}).get<int>("code_low"), 100);
    EXPECT_FALSE(parseArgs(s, {"--safe-on-error=off"}).get<bool>("safe_on_error"));
    EXPECT_TRUE(parseArgs(s, {"--safe-on-error=on"}).get<bool>("safe_on_error"));
    EXPECT_FALSE(parseArgs(s, {"--no-safe-on-error"}).get<bool>("safe_on_error"));
    EXPECT_FALSE(parseArgs(s, {"--no-safe_on_error"}).get<bool>("safe_on_error"));
    EXPECT_EQ(parseError(s, {"--code-low=9000"}).code, Exit::Range);
    EXPECT_EQ(parseError(s, {"--code-lo=1"}).code, Exit::Param);
    EXPECT_EQ(parseError(s, {"--no-code-low"}).code, Exit::Param);  // not a Bool
}

TEST(Parse, NumbersAndRanges) {
    const auto spec = acquireLike();
    EXPECT_EQ(parseArgs(spec, {"0x10"}).get<int>("size"), 16);
    EXPECT_EQ(parseArgs(spec, {"+5"}).get<int>("size"), 5);
    Error e = parseError(spec, {"99999"});
    EXPECT_EQ(e.code, Exit::Range);
    EXPECT_DOUBLE_EQ(e.details.at("range").at("max").asDouble(), 16384);
    EXPECT_EQ(e.details.at("option").asString(), "size");
    EXPECT_EQ(parseError(spec, {"0"}).code, Exit::Range);
    EXPECT_EQ(parseError(spec, {"abc"}).code, Exit::Param);
    EXPECT_EQ(parseError(spec, {"-5"}).code, Exit::Param);  // negative to a uint
    EXPECT_EQ(parseError(spec, {"10x"}).code, Exit::Param);
    EXPECT_EQ(parseError(spec, {"-l", "nan", "1"}).code, Exit::Param);
    EXPECT_EQ(parseError(spec, {"-l", "inf", "1"}).code, Exit::Param);
    EXPECT_EQ(parseError(spec, {"-l", "30", "1"}).code, Exit::Range);
    EXPECT_EQ(parseError(spec, {"18446744073709551616"}).code, Exit::Param);  // above uint64
}

TEST(Parse, MissingValue) {
    const auto spec = acquireLike();
    Error e = parseError(spec, {"100", "-t"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_NE(e.message.find("needs a value"), std::string::npos);
    e = parseError(spec, {"-t", "-x", "100"});  // the next argument is an option, not a value
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_NE(e.message.find("needs a value"), std::string::npos);
}

TEST(Parse, UnknownOptions) {
    const auto spec = acquireLike();
    Error e = parseError(spec, {"--sise=5"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_EQ(e.details.at("option").asString(), "--sise");
    EXPECT_EQ(e.details.at("suggestion").asString(), "--size");
    e = parseError(spec, {"-xo", "1"});  // no clusters of short flags
    EXPECT_EQ(e.code, Exit::Param);
    e = parseError(spec, {"-q", "1"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_EQ(parseError(spec, {"--hex=1", "1"}).code, Exit::Param);  // a flag takes no value
}

TEST(Parse, RepeatAndRequired) {
    const auto spec = acquireLike();
    EXPECT_EQ(parseError(spec, {"-x", "-x", "1"}).code, Exit::Param);
    const auto v = parseArgs(spec, {"--atten", "1", "--atten", "20", "1"});
    ASSERT_EQ(v.all("atten").size(), 2u);
    EXPECT_EQ(std::get<uint64_t>(v.all("atten")[1]), 20u);
    const Error e = parseError(spec, {"-x"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_NE(e.message.find("Missing required option --size"), std::string::npos);
}

TEST(Parse, PositionalByNameLeavesSlot) {
    const auto v = parseArgs(acquireLike(), {"--size", "100", "4"});
    EXPECT_EQ(v.get<int>("size"), 100);
    EXPECT_EQ(v.get<int>("dec"), 4);
}

TEST(Parse, Separator) {
    ToolSpec s("t", "T");
    s.option("text").type(Type::String).positional(0).help("Text");
    s.option("n").type(Type::Int).positional(1).help("N");
    s.addStandardOptions();
    const auto v = parseArgs(s, {"--", "--json", "-5"});
    EXPECT_EQ(v.get<std::string>("text"), "--json");
    EXPECT_EQ(v.get<int>("n"), -5);
    EXPECT_FALSE(v.isExplicit("json"));
    EXPECT_EQ(parseArgs(s, {"x", "-7"}).get<int>("n"), -7);  // a negative number is positional
}

TEST(Parse, MonitorForms) {
    const auto spec = monitorLike();
    auto v = parseArgs(spec, {"0x40000000"});
    EXPECT_EQ(v.action(), "");
    EXPECT_EQ(v.get<uint64_t>("address"), 0x40000000u);
    v = parseArgs(spec, {"0x40000000", "16"});
    EXPECT_EQ(v.get<int>("count"), 16);
    v = parseArgs(spec, {"-sdac", "0.1", "0.2", "0.3", "1.8"});
    EXPECT_EQ(v.action(), "sdac");
    EXPECT_DOUBLE_EQ(v.get<double>("ao3"), 1.8);
    EXPECT_EQ(parseArgs(spec, {"-ams_graph"}).action(), "ams_graph");
    EXPECT_EQ(parseArgs(spec, {"-ams"}).action(), "ams");
    EXPECT_EQ(parseError(spec, {"-sdac", "0.1", "0.2"}).code, Exit::Param);
}

TEST(Parse, AttachedValues) {
    const auto spec = daisyLike();
    EXPECT_TRUE(parseArgs(spec, {"-e"}).get<bool>("enable"));
    EXPECT_FALSE(parseArgs(spec, {"-e0"}).get<bool>("enable"));
    EXPECT_FALSE(parseArgs(spec, {"-e=0"}).get<bool>("enable"));
    EXPECT_TRUE(parseArgs(spec, {"-e1"}).get<bool>("enable"));
    EXPECT_DOUBLE_EQ(parseArgs(spec, {"-a1.5"}).get<double>("debounce"), 1.5);
    EXPECT_DOUBLE_EQ(parseArgs(spec, {"-a", "2"}).get<double>("debounce"), 2.0);
    EXPECT_EQ(parseError(spec, {"-a-1"}).code, Exit::Range);
}

TEST(Parse, GenerateRow) {
    const auto spec = generateLike();
    auto v = parseArgs(spec, {"1", "0.5", "1000"});
    EXPECT_EQ(v.get<int>("ch"), 1);
    EXPECT_DOUBLE_EQ(v.get<double>("amp"), 0.5);
    EXPECT_DOUBLE_EQ(v.get<double>("freq"), 1000);
    EXPECT_EQ(v.get<std::string>("type"), "sine");
    v = parseArgs(spec, {"2", "1", "1e6", "sqr", "-c"});
    EXPECT_EQ(v.get<std::string>("type"), "sqr");
    EXPECT_TRUE(v.get<bool>("calib_off"));
    EXPECT_EQ(parseError(spec, {"3", "1", "1"}).code, Exit::Range);
    EXPECT_EQ(parseError(spec, {"1", "1"}).code, Exit::Param);  // freq missing
}

TEST(Parse, OptionNotOfTheAction) {
    ToolSpec s("t", "T");
    s.option("key").type(Type::String).help("Key");
    s.option("count").type(Type::UInt).help("Count");
    s.action("get").alias("--get").option("key").help("Get");
    s.addStandardOptions();
    EXPECT_EQ(parseArgs(s, {"--get", "--key", "a", "--json"}).get<std::string>("key"), "a");  // standard ones always apply
    const Error e = parseError(s, {"--get", "--count", "2"});
    EXPECT_EQ(e.code, Exit::Param);
    EXPECT_NE(e.message.find("does not apply to --get"), std::string::npos);
}

TEST(Parse, ValuesTypedAccess) {
    const auto v = parseArgs(acquireLike(), {"300", "-l", "0.5"});
    EXPECT_EQ(v.get<std::string>("size"), "300");  // numbers as text
    EXPECT_DOUBLE_EQ(v.get<float>("size"), 300.0);
    EXPECT_THROW(static_cast<void>(v.get<uint8_t>("size")), CliError);  // does not fit
    EXPECT_THROW(static_cast<void>(v.get<int>("tr_level")), CliError);  // a double
    EXPECT_THROW(static_cast<void>(v.get<int>("missing")), CliError);
    try {
        static_cast<void>(v.get<int>("missing"));
    } catch (const CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Internal);
    }
}

TEST(Parse, StandardFlagsAreOptions) {
    const auto v = parseArgs(acquireLike(), {"1", "--json", "--quiet"});
    EXPECT_TRUE(v.isExplicit("json"));
    EXPECT_TRUE(v.get<bool>("quiet"));
    EXPECT_EQ(parseError(acquireLike(), {"1", "-v"}).code, Exit::Param);  // no short -v for --version
}

TEST(Parse, OneSignOnly) {
    ToolSpec s("t", "T");
    s.option("n").type(Type::Int).help("N");
    s.option("x").type(Type::Float).help("X");
    s.addStandardOptions();
    EXPECT_EQ(parseArgs(s, {"--n", "+5"}).get<int>("n"), 5);
    EXPECT_EQ(parseArgs(s, {"--n", "-5"}).get<int>("n"), -5);
    EXPECT_DOUBLE_EQ(parseArgs(s, {"--x", "+1.5"}).get<double>("x"), 1.5);
    for (const char* bad : {"+-5", "-+5", "--5", "++5"}) {
        EXPECT_EQ(parseError(s, {std::string("--n=") + bad}).code, Exit::Param) << bad;
        EXPECT_EQ(parseError(s, {std::string("--x=") + bad}).code, Exit::Param) << bad;
    }
}

TEST(Parse, RangeMessageInPositionalNotation) {
    ToolSpec s("t", "T");
    s.option("freq").type(Type::Float).range({0, 50e6}).help("Hz");
    s.addStandardOptions();
    const Error e = parseError(s, {"--freq", "6e7"});
    EXPECT_EQ(e.code, Exit::Range);
    EXPECT_NE(e.message.find("[0..50000000]"), std::string::npos) << e.message;
}

TEST(Parse, RemediesPointToHelpOrChoices) {
    Error e = parseError(profilesLike(), {"-pxyz"});
    EXPECT_EQ(e.remedy, "Run 'profiles --help' for the options.");
    e = parseError(profilesLike(), {"-v", "foo"});
    EXPECT_EQ(e.remedy, "Choices: osc_rate, fast_adc_bits, e3");
    e = parseError(acquireLike(), {"99999"});
    EXPECT_EQ(e.remedy, "Run 'acquire --help' for the options.");
}

TEST(Parse, AnActionWithoutOptions) {
    rp::cli::ToolSpec spec("t", "Test");
    spec.action("release").alias("--release").noOptions().help("x");
    spec.action("take").alias("--take").option("ttl").help("x");
    spec.action("any").alias("--any").help("x");
    spec.option("ttl").type(rp::cli::Type::UInt).help("x");
    spec.addStandardOptions();
    const auto parseArgs = [&](std::vector<std::string> args) -> rp::cli::Exit {
        args.insert(args.begin(), "t");
        std::vector<char*> argv;
        for (auto& a : args) {
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);
        try {
            rp::cli::parse(spec, static_cast<int>(args.size()), argv.data());
        } catch (const rp::cli::CliError& e) {
            return e.error().code;
        }
        return rp::cli::Exit::Ok;
    };
    EXPECT_EQ(parseArgs({"--release", "--ttl", "5"}), rp::cli::Exit::Param);
    EXPECT_EQ(parseArgs({"--release", "--json"}), rp::cli::Exit::Ok) << "the standard options stay";
    EXPECT_EQ(parseArgs({"--take", "--ttl", "5"}), rp::cli::Exit::Ok);
    EXPECT_EQ(parseArgs({"--any", "--ttl", "5"}), rp::cli::Exit::Ok) << "not restricted";
    const auto d = rp::cli::describe(spec);
    EXPECT_EQ(rp::cli::toString(d.at("actions").at(0).at("options")), "[]");
    EXPECT_EQ(rp::cli::toString(d.at("actions").at(1).at("options")), R"(["ttl"])");
    EXPECT_TRUE(d.at("actions").at(2).at("options").isNull());
    EXPECT_TRUE(rp::cli::testing::checkDescribe(d).empty());
}
