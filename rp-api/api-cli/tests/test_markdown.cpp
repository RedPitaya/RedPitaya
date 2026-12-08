#include <gtest/gtest.h>

#include <string>

#include "rp-cli/describe.h"
#include "rp-cli/help.h"

using namespace rp::cli;

namespace {

auto full() -> ToolSpec {
    ToolSpec s("full", "Every kind of option and action");
    s.option("size").shortName('s').type(Type::UInt).unit("samples").range({1, 16384}).def(uint64_t{1024}).positional(0).help("Samples");
    s.option("level").type(Type::Float).unit("V").range({-1, 1}).def(0.5).group("Signal").help("Level a|b");
    s.option("mode").type(Type::Enum).choices({"fast", "slow"}).def(std::string("fast")).group("Mode").help("Mode");
    s.option("dc").type(Type::Bool).def(true).group("Signal").help("DC");
    s.option("debounce").type(Type::Duration).range({8e-9, 0.008338}).help("Debouncer");
    s.option("big").type(Type::Float).range({0, 1e22}).def(1e-5).help("Big");
    s.option("whole").type(Type::Float).range({0, 125e6}).def(2.0).help("Whole");
    s.option("verbose_old").alias("-vo").deprecated({"3.06", "--verbose", "kept for the old scripts"}).help("Old flag");
    s.option("secret").hidden().help("Hidden");
    s.action("print").alias("-p").alias("--print").help("Print").isDefault();
    s.action("value").alias("-v").arg("key", Type::Enum, "Key").argChoices({"a", "b"}).help("Value x|y");
    s.field("size", FieldType::UInt, "Samples").unit("samples");
    s.field("value", FieldType::Float, "The value").unit("V").action("value").nullable();
    s.example({"-p --json", "Print as JSON", true});
    s.addStandardOptions();
    return s;
}

auto render(const ToolSpec& spec, const std::string& intro = "") -> std::string {
    return renderMarkdown(describe(spec), intro);
}

auto has(const std::string& text, const std::string& part) -> bool {
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST(Markdown, IntroFirstTrailingSpaceDropped) {
    const std::string md = render(full(), "# full\n\nWhat it does.\n\n\n");
    EXPECT_EQ(md.rfind("# full\n\nWhat it does.\n\n## Actions\n", 0), 0U) << md;
}

TEST(Markdown, WithoutIntroTheNameAndSummary) {
    const std::string md = render(full());
    EXPECT_EQ(md.rfind("# full\n\nEvery kind of option and action\n\n## Actions\n", 0), 0U) << md;
}

TEST(Markdown, ActionsWithTheDefaultAndEscapedBars) {
    const std::string md = render(full());
    EXPECT_TRUE(has(md, "| Action | What |\n|---|---|\n| `-p --print` (default) | Print |\n| `-v` | Value x\\|y |\n")) << md;
}

TEST(Markdown, NoActionsNoActionsSection) {
    ToolSpec s("plain", "No actions");
    s.option("x").type(Type::Int).help("X");
    s.addStandardOptions();
    const std::string md = render(s);
    EXPECT_FALSE(has(md, "## Actions"));
    EXPECT_TRUE(has(md, "# plain\n\nNo actions\n\n\n## Options\n")) << md;
}

TEST(Markdown, OptionsByGroupInTheOrderOfTheirFirstOption) {
    const std::string md = render(full());
    const auto other = md.find("**Other**");
    const auto signal = md.find("**Signal**");
    const auto mode = md.find("**Mode**");
    ASSERT_NE(other, std::string::npos);
    ASSERT_NE(signal, std::string::npos);
    ASSERT_NE(mode, std::string::npos);
    EXPECT_LT(other, signal);
    EXPECT_LT(signal, mode);
    // one Signal group with both of its options; one Other group with every option without a group
    EXPECT_EQ(md.find("**Signal**", signal + 1), std::string::npos);
    EXPECT_EQ(md.find("**Other**", other + 1), std::string::npos);
    EXPECT_TRUE(has(md, "**Signal**\n\n| Option | Value | What |\n|---|---|---|\n| `--level` | float (V) -1..1, default 0.5 | Level a\\|b |\n"
                        "| `--dc` | bool, default True | DC |\n"))
        << md;
    EXPECT_TRUE(has(md, "| `--mode` | fast\\|slow, default fast | Mode |")) << md;
}

TEST(Markdown, ValuesAsTheReferenceReadmes) {
    const std::string md = render(full());
    EXPECT_TRUE(has(md, "| `-s, --size` | uint (samples) 1..16384, default 1024 | Samples |")) << md;
    EXPECT_TRUE(has(md, "| `--debounce` | duration (s) 8e-09..0.008338 | Debouncer |")) << md;
    EXPECT_TRUE(has(md, "| `--big` | float 0..1e+22, default 1e-05 | Big |")) << md;
    EXPECT_TRUE(has(md, "| `--whole` | float 0..125000000, default 2 | Whole |")) << md;
}

TEST(Markdown, DeprecatedHiddenAndStandard) {
    const std::string md = render(full());
    EXPECT_TRUE(has(md, "| `--verbose_old, -vo` | flag | Old flag (deprecated since 3.06; use --verbose; kept for the old scripts) |")) << md;
    EXPECT_FALSE(has(md, "secret"));
    EXPECT_FALSE(has(md, "| `--json`"));
    EXPECT_TRUE(has(md, "\nStandard options of every rp-cli tool: `--json`, `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.\n")) << md;
}

TEST(Markdown, OtherStandardOptions) {
    ToolSpec s("own", "Its own --json");
    s.option("json").type(Type::String).help("A JSON file");
    s.addStandardOptions();
    const std::string md = render(s);
    EXPECT_TRUE(has(md, "| `--json` | string | A JSON file |")) << md;
    EXPECT_TRUE(has(md, "\nStandard options: `--quiet`, `--verbose`, `--help`, `--describe`, `--version`.\n")) << md;
}

TEST(Markdown, ModelSentenceOnlyWithAModel) {
    ToolSpec s = full();
    EXPECT_FALSE(has(render(s), "For a "));
    s.boardModel({2, "STEMlab 125-14 v1.1"});
    EXPECT_TRUE(has(render(s), "## Options\n\nFor a STEMlab 125-14 v1.1; `--help` and `--describe` on a board give the ranges and choices of its model.\n\n\n**Other**"));
}

TEST(Markdown, ExamplesExitCodesAndResult) {
    const std::string md = render(full());
    EXPECT_TRUE(has(md, "## Examples\n\n```\nfull -p --json\n```\nPrint as JSON\n\n## Exit codes\n\n| Code | Name | What to do |\n|---|---|---|\n| 0 | OK |  |\n")) << md;
    EXPECT_TRUE(has(md, "| 130 | E_INTERRUPTED | ")) << md;
    EXPECT_TRUE(has(md, "## Result\n\n| Field | Type | Unit | Action | What |\n|---|---|---|---|---|\n| `size` | uint | samples |  | Samples |\n"
                        "| `value` | float or null | V | value | The value |\n"))
        << md;
    EXPECT_EQ(md.back(), '\n');
    EXPECT_NE(md[md.size() - 2], '\n');
}

TEST(Markdown, NoExamplesNoResult) {
    ToolSpec s("bare", "Nothing");
    s.addStandardOptions();
    const std::string md = render(s);
    EXPECT_FALSE(has(md, "## Examples"));
    EXPECT_FALSE(has(md, "## Result"));
    EXPECT_FALSE(has(md, "envelope"));
    EXPECT_TRUE(has(md, "## Exit codes")) << md;
}

TEST(Markdown, Deterministic) {
    EXPECT_EQ(render(full(), "# x"), render(full(), "# x"));
}

TEST(Markdown, AnyDescriptionDocument) {
    // a description made by hand (rpsa_client makes its own): missing keys are left out
    Json d = Json::object();
    d["tool"] = "client";
    d["summary"] = "A client";
    Json o = Json::object();
    o["name"] = "limit";
    o["forms"] = Json::array();
    o["forms"].pushBack("--limit");
    o["type"] = "size";
    o["unit"] = "B";
    o["minimum"] = 1;
    o["help"] = "Limit";
    d["options"] = Json::array();
    d["options"].pushBack(o);
    const std::string md = renderMarkdown(d);
    EXPECT_TRUE(has(md, "**Other**\n\n| Option | Value | What |\n|---|---|---|\n| `--limit` | size (B) >= 1 | Limit |\n")) << md;
    EXPECT_FALSE(has(md, "Standard options"));
}
