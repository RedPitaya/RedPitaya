#include <gtest/gtest.h>

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "rp-cli/help.h"
#include "rp-cli/testing.h"
#include "rp-cli/version.h"

using namespace rp::cli;
using rp::cli::testing::runInProcess;

namespace {

auto sample() -> ToolSpec {
    ToolSpec s("acquire", "Capture samples from the fast ADC.");
    s.description("Prints the samples or writes them to a file.");
    s.option("size").type(Type::UInt).unit("samples").range({1, 16384}).positional(0).required().help("Number of samples");
    s.option("tr_ch").shortName('t').alias("--trig").type(Type::Enum).choices({"1P", "1N"}).valueName("SRC").help("Trigger source");
    s.option("dc").type(Type::Bool).help("DC coupling");
    s.option("secret").hidden().help("Hidden");
    s.option("calib").type(Type::Path).group("Calibration").kind(Kind::Destructive).help("Calibration file");
    s.action("info").alias("-i").alias("--info").help("Board info");
    s.action("value").alias("-v").arg("key", Type::Enum, "Key").argChoices({"a", "b"}).help("A value");
    s.field("action", FieldType::String, "The action");
    s.field("size", FieldType::UInt, "Samples").unit("samples").nullable();
    s.addStandardOptions();
    return s;
}

// Words of the text joined by single spaces: the help wraps lines anywhere between words.
auto words(const std::string& text) -> std::string {
    std::istringstream in(text);
    std::string word;
    std::string out;
    while (in >> word) {
        out += (out.empty() ? "" : " ") + word;
    }
    return out;
}

auto contains(const std::string& text, const std::string& part) -> bool {
    return words(text).find(words(part)) != std::string::npos;
}

}  // namespace

TEST(Help, Content) {
    const std::string h = renderHelp(sample(), 100);
    EXPECT_EQ(h.rfind("Usage: acquire [ACTION] [OPTIONS] SIZE\n\nCapture samples from the fast ADC.\n", 0), 0u) << h;
    EXPECT_TRUE(contains(h, "Prints the samples or writes them to a file."));
    EXPECT_TRUE(contains(h, "-i, --info"));
    EXPECT_TRUE(contains(h, "-v KEY"));
    EXPECT_TRUE(contains(h, "KEY: a, b"));
    EXPECT_TRUE(contains(h, "--size N"));
    EXPECT_TRUE(contains(h, "[1..16384] (samples)"));
    EXPECT_TRUE(contains(h, "Also as positional argument 1. Required"));
    EXPECT_TRUE(contains(h, "-t, --tr_ch, --trig SRC"));
    EXPECT_TRUE(contains(h, "SRC: 1P, 1N"));
    EXPECT_TRUE(contains(h, "--no-dc for false"));
    EXPECT_TRUE(contains(h, "Changes the board"));
    EXPECT_FALSE(contains(h, "secret"));
    EXPECT_TRUE(contains(h, "-h, --help"));
}

TEST(Help, GroupsAndOutputLast) {
    const std::string h = renderHelp(sample(), 100);
    const auto actions = h.find("\nActions:\n");
    const auto options = h.find("\nOptions:\n");
    const auto calib = h.find("\nCalibration:\n");
    const auto output = h.find("\nOutput:\n");
    ASSERT_NE(actions, std::string::npos);
    ASSERT_NE(output, std::string::npos);
    EXPECT_LT(actions, options);
    EXPECT_LT(options, calib);
    EXPECT_LT(calib, output);
}

TEST(Help, WrapsToWidth) {
    const std::string h = renderHelp(sample(), 40);
    std::istringstream lines(h);
    std::string line;
    while (std::getline(lines, line)) {
        // a single word longer than the column may stick out; nothing here is
        EXPECT_LE(line.size(), 40u) << line;
    }
}

TEST(Help, UsageLineOverride) {
    ToolSpec s("generate", "G");
    s.usageLine("generate channel amplitude frequency [type]");
    s.addStandardOptions();
    EXPECT_EQ(renderHelp(s).rfind("Usage: generate channel amplitude frequency [type]\n", 0), 0u);
}

TEST(Help, Version) {
    const ToolSpec s = sample();
    EXPECT_EQ(renderVersion(s), std::string("acquire ") + buildVersion() + "-" + buildRevision());
    EXPECT_EQ(toString(versionJson(s)), std::string(R"({"tool":"acquire","version":")") + buildVersion() + R"(","revision":")" + buildRevision() + "\"}");
}

// run(spec, ...)

namespace {
auto echoBody(const Values& v, Output& out) -> int {
    out.result()["action"] = v.action();
    out.result()["size"] = v.has("size") ? Json(v.get<uint64_t>("size")) : Json();
    std::fputs("body ran\n", out.isJson() ? stderr : out.text());
    return 0;
}
}  // namespace

TEST(RunSpec, BodyGetsValues) {
    const auto r = runInProcess(sample(), {"--json", "100"}, echoBody);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(contains(r.out, R"("result":{"action":"","size":100})")) << r.out;
}

TEST(RunSpec, ParseErrorInJsonMode) {
    // --json after the bad option still gives the envelope
    const auto r = runInProcess(sample(), {"--sise", "5", "--json"}, echoBody);
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_TRUE(contains(r.out, R"("name":"E_PARAM")"));
    EXPECT_TRUE(contains(r.out, R"("suggestion":"--size")"));
    EXPECT_FALSE(contains(r.err, "body ran"));
}

TEST(RunSpec, RangeErrorInTextMode) {
    const auto r = runInProcess(sample(), {"99999"}, echoBody);
    EXPECT_EQ(r.exitCode, 3);
    EXPECT_EQ(r.out, "");
    EXPECT_TRUE(contains(r.err, "acquire: error: Value 99999 of size is out of range [1..16384]")) << r.err;
}

TEST(RunSpec, Help) {
    const auto r = runInProcess(sample(), {"--help"}, echoBody);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out.rfind("Usage: acquire", 0), 0u);
    EXPECT_FALSE(contains(r.out, "body ran"));
    const auto shortForm = runInProcess(sample(), {"-h"}, echoBody);
    EXPECT_EQ(shortForm.out, r.out);
    const auto json = runInProcess(sample(), {"--help", "--json"}, echoBody);
    EXPECT_TRUE(contains(json.out, R"("result":{"help":"Usage: acquire)"));
}

TEST(RunSpec, HelpWinsOverMissingRequired) {
    // "acquire --help" without SIZE: the help, not an error about SIZE
    const auto r = runInProcess(sample(), {"--help"}, echoBody);
    EXPECT_EQ(r.exitCode, 0);
}

TEST(RunSpec, Version) {
    const auto r = runInProcess(sample(), {"--version"}, echoBody);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, renderVersion(sample()) + "\n");
    const auto json = runInProcess(sample(), {"--version", "--json"}, echoBody);
    EXPECT_TRUE(contains(json.out, R"("result":{"tool":"acquire","version":)"));
}

TEST(RunSpec, BrokenTableIsInternal) {
    ToolSpec s("t", "T");
    s.option("a").shortName('x').help("A");
    s.option("b").shortName('x').help("B");
    s.addStandardOptions();
    const auto r = runInProcess(s, {"--json"}, echoBody);
    EXPECT_EQ(r.exitCode, 9);
    EXPECT_TRUE(contains(r.out, R"("name":"E_INTERNAL")"));
    EXPECT_TRUE(contains(r.out, R"("problems":["form '-x' of option 'b' is already used by option 'a'"])")) << r.out;
}

TEST(RunSpec, ToolOwnedStandardName) {
    // a tool that gives --json its own meaning (rpsa_client: JSON Lines events) keeps the text mode
    ToolSpec s("client", "C");
    s.option("json").help("Events as JSON Lines");
    s.addStandardOptions();
    bool sawJson = false;
    const auto r = runInProcess(s, {"--json"}, [&](const Values& v, Output& out) {
        sawJson = v.get<bool>("json");
        EXPECT_FALSE(out.isJson());
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(sawJson);
    EXPECT_EQ(r.out, "");
}

TEST(RunSpec, Verbosity) {
    const auto r = runInProcess(sample(), {"1", "--quiet"}, [](const Values&, Output& out) {
        out.info("hidden");
        return 0;
    });
    EXPECT_EQ(r.err, "");
}

TEST(Help, GoldenText) {
    // the whole layout of a small table: any change of the format shows here
    ToolSpec s("gen", "Generate a signal.");
    s.option("freq").shortName('f').type(Type::Float).unit("Hz").range({0, 50e6}).def(1000.0).help("Frequency");
    s.option("wave").type(Type::Enum).choices({"sine", "sqr"}).help("Waveform");
    s.action("stop").alias("--stop").help("Stop the generator");
    s.addStandardOptions();
    const std::string expected =
        "Usage: gen [ACTION] [OPTIONS]\n"
        "\n"
        "Generate a signal.\n"
        "\n"
        "Actions:\n"
        "  --stop             Stop the generator\n"
        "\n"
        "Options:\n"
        "  -f, --freq X       Frequency [0..50000000] (Hz). Default: 1000\n"
        "      --wave CHOICE  Waveform. CHOICE: sine, sqr\n"
        "\n"
        "Output:\n"
        "  -h, --help         Show this help and exit\n"
        "      --version      Show the version and exit\n"
        "      --describe     Print the description of the tool as JSON and exit\n"
        "      --json         Print the result as one JSON line (rp-cli/1 envelope)\n"
        "      --quiet        Print no informational messages on stderr\n"
        "      --verbose      Print debug messages on stderr\n";
    EXPECT_EQ(renderHelp(s, 100), expected);
}

TEST(Help, WidthFromColumns) {
    ::setenv("COLUMNS", "40", 1);
    const std::string narrow = renderHelp(sample());
    ::unsetenv("COLUMNS");
    std::istringstream lines(narrow);
    std::string line;
    while (std::getline(lines, line)) {
        EXPECT_LE(line.size(), 40u) << line;
    }
    ::setenv("COLUMNS", "junk", 1);
    EXPECT_EQ(renderHelp(sample()), renderHelp(sample(), 80));  // unreadable: 80
    ::unsetenv("COLUMNS");
}

TEST(Help, DefaultOnlyWithJson) {
    ToolSpec s("t", "T");
    s.action("print").alias("-p").help("Print").isDefault(true);
    s.action("list").alias("-l").help("List");
    s.addStandardOptions();
    const std::string h = renderHelp(s, 100);
    EXPECT_NE(h.find("Print (default with --json)"), std::string::npos) << h;
    EXPECT_EQ(h.find("Print (default)"), std::string::npos);
}
