#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "rp-cli/spec.h"

using namespace rp::cli;

namespace {

auto mentions(const std::vector<std::string>& problems, const std::string& part) -> bool {
    return std::any_of(problems.begin(), problems.end(), [&](const std::string& p) { return p.find(part) != std::string::npos; });
}

auto goodSpec() -> ToolSpec {
    ToolSpec spec("tool", "A tool");
    spec.option("size").shortName('s').type(Type::UInt).range({1, 16384}).def(uint64_t{16384}).positional(0).help("Samples");
    spec.option("mode").type(Type::Enum).choices({"a", "b"}).def(std::string("a")).help("Mode");
    spec.option("level").shortName('l').type(Type::Float).range({-1, 1}).help("Level");
    spec.option("on").type(Type::Bool).help("Switch");
    spec.action("print").alias("-p").help("Print").isDefault();
    spec.action("value").alias("-v").arg("key", Type::Enum, "Key").argChoices({"x", "y"}).help("Value");
    spec.addStandardOptions();
    return spec;
}

}  // namespace

TEST(Spec, GoodTableHasNoProblems) {
    const auto problems = goodSpec().validate();
    EXPECT_TRUE(problems.empty()) << problems.front();
}

TEST(Spec, StandardOptions) {
    const ToolSpec spec = goodSpec();
    for (const char* name : {"help", "version", "json", "quiet", "verbose"}) {
        const OptionSpec* o = spec.findOption(name);
        ASSERT_NE(o, nullptr) << name;
        EXPECT_TRUE(o->isStandard()) << name;
        EXPECT_TRUE(spec.hasStandard(name)) << name;
    }
    EXPECT_EQ(spec.findOption("help")->shortLetter(), 'h');
    EXPECT_EQ(spec.findOption("version")->shortLetter(), 0);  // -v stays free for the tool
}

TEST(Spec, ShortHOnlyIfFree) {
    ToolSpec spec("t", "T");
    spec.option("hex").shortName('h').help("Hex");
    spec.addStandardOptions();
    EXPECT_EQ(spec.findOption("help")->shortLetter(), 0);
    EXPECT_TRUE(spec.validate().empty());
}

TEST(Spec, ToolKeepsItsOwnStandardName) {
    ToolSpec spec("t", "T");
    spec.option("json").type(Type::String).help("JSON Lines events");  // like rpsa_client
    spec.addStandardOptions();
    EXPECT_FALSE(spec.hasStandard("json"));
    EXPECT_TRUE(spec.hasStandard("quiet"));
    EXPECT_EQ(spec.findOption("json")->valueType(), Type::String);
}

TEST(Spec, Problems) {
    {
        ToolSpec s("t", "T");
        s.option("a").shortName('x').help("A");
        s.option("b").shortName('x').help("B");
        EXPECT_TRUE(mentions(s.validate(), "form '-x'"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").help("A");
        s.action("b").alias("--a").help("B");
        EXPECT_TRUE(mentions(s.validate(), "form '--a'"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").help("A");
        s.option("a").help("A again");
        EXPECT_TRUE(mentions(s.validate(), "duplicate option 'a'"));
    }
    {
        ToolSpec s("t", "T");
        s.option("n").type(Type::UInt).range({1, 10}).def(uint64_t{20}).help("N");
        EXPECT_TRUE(mentions(s.validate(), "default is out of range"));
    }
    {
        ToolSpec s("t", "T");
        s.option("n").type(Type::UInt).def(int64_t{2}).help("N");
        EXPECT_TRUE(mentions(s.validate(), "default is not a uint"));
    }
    {
        ToolSpec s("t", "T");
        s.option("m").type(Type::Enum).choices({"a"}).def(std::string("z")).help("M");
        EXPECT_TRUE(mentions(s.validate(), "not one of the choices"));
    }
    {
        ToolSpec s("t", "T");
        s.option("m").type(Type::Enum).help("M");
        EXPECT_TRUE(mentions(s.validate(), "Enum without choices"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").type(Type::UInt).positional(0).help("A");
        s.option("b").type(Type::UInt).positional(2).help("B");
        EXPECT_TRUE(mentions(s.validate(), "gap before 2"));
    }
    {
        ToolSpec s("t", "T");
        s.option("f").required().help("F");  // a flag
        EXPECT_TRUE(mentions(s.validate(), "is a flag"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").type(Type::String);
        EXPECT_TRUE(mentions(s.validate(), "has no help"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").type(Type::String).alias("sdac").help("A");
        EXPECT_TRUE(mentions(s.validate(), "is not a form"));
    }
    {
        ToolSpec s("t", "T");
        s.action("a").alias("-a").optionalArg("x", Type::String, "X").arg("y", Type::String, "Y").help("A");
        EXPECT_TRUE(mentions(s.validate(), "required argument 'y' after an optional one"));
    }
    {
        ToolSpec s("t", "T");
        s.action("a").alias("-a").help("A").isDefault();
        s.action("b").alias("-b").help("B").isDefault();
        EXPECT_TRUE(mentions(s.validate(), "more than one default action"));
    }
    {
        ToolSpec s("t", "T");
        s.action("a").alias("-a").option("nope").help("A");
        EXPECT_TRUE(mentions(s.validate(), "unknown option 'nope'"));
    }
    {
        ToolSpec s("t", "T");
        s.action("a").help("A");
        EXPECT_TRUE(mentions(s.validate(), "no command-line form"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").type(Type::String).attachedValue().help("A");
        EXPECT_TRUE(mentions(s.validate(), "attached value but has no short name"));
    }
}

TEST(Spec, ReferencesStayValid) {
    ToolSpec spec("t", "T");
    OptionSpec& first = spec.option("first").help("First");
    for (int i = 0; i < 100; ++i) {
        spec.option("o" + std::to_string(i)).help("x");
    }
    first.type(Type::UInt);  // the reference survives the growth of the table
    EXPECT_EQ(spec.findOption("first")->valueType(), Type::UInt);
}

TEST(Spec, NamesAndForms) {
    {
        ToolSpec s("t", "T");
        s.option("bad name").type(Type::String).help("Space");
        EXPECT_TRUE(mentions(s.validate(), "the name must be lowercase"));
    }
    {
        ToolSpec s("t", "T");
        s.option("Size").type(Type::UInt).help("Upper case");
        EXPECT_TRUE(mentions(s.validate(), "the name must be lowercase"));
    }
    {
        ToolSpec s("t", "T");
        s.option("ok_name-2").type(Type::UInt).help("Fine");
        EXPECT_TRUE(s.validate().empty());
    }
    {
        ToolSpec s("t", "T");
        s.action("dash").alias("-").help("A bare dash is stdin by convention");
        EXPECT_TRUE(mentions(s.validate(), "is not a form"));
    }
    {
        ToolSpec s("t", "T");
        s.action("sep").alias("--").help("The end of options");
        EXPECT_TRUE(mentions(s.validate(), "is not a form"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").type(Type::String).alias("-a=b").help("A");
        EXPECT_TRUE(mentions(s.validate(), "is not a form"));
    }
    {
        ToolSpec s("t", "T");
        s.option("a").shortName('-').help("A");
        EXPECT_TRUE(mentions(s.validate(), "short name must be a letter or a digit"));
    }
    {
        ToolSpec s("t", "T");
        s.action("Print").alias("-p").help("Upper case");
        EXPECT_TRUE(mentions(s.validate(), "the name must be lowercase"));
    }
}
