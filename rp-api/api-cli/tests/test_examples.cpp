#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include "rp-cli/testing.h"

using namespace rp::cli;
using rp::cli::testing::ExampleRun;
using rp::cli::testing::runExamples;
using rp::cli::testing::splitArgs;

namespace {

struct Tool {
    ToolSpec spec{"ex", "Examples"};
    FieldRef level;
    Tool() : level(spec.field("level", FieldType::Float, "Level").unit("V")) {
        spec.option("level").type(Type::Float).unit("V").range({-1, 1}).help("Level");
        spec.option("label").type(Type::String).help("Label");
        spec.example({"--level 0.5", "Set", true});
        spec.example({"--level 0.25 --label 'a b' --json", "Set with a label", true});
        spec.example({"--level 1", "Needs the board", false});
        spec.addStandardOptions();
    }
};

}  // namespace

TEST(Examples, SplitArgsLikeAShell) {
    EXPECT_EQ(splitArgs("  -a 1  --b 'x y' \"z w\" ''  "), (std::vector<std::string>{"-a", "1", "--b", "x y", "z w", ""}));
    EXPECT_TRUE(splitArgs("").empty());
    EXPECT_THROW(splitArgs("--b 'x"), std::invalid_argument);
}

TEST(Examples, RunnableOnesRunWithJson) {
    Tool t;
    std::vector<std::string> labels;
    std::vector<ExampleRun> runs;
    const auto problems = runExamples(
        t.spec,
        [&](const Values& v, Output& out) {
            out.set(t.level, v.get<double>("level"));
            labels.push_back(v.has("label") ? v.get<std::string>("label") : "-");
            return 0;
        },
        &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    ASSERT_EQ(runs.size(), 2U);
    EXPECT_EQ(labels, (std::vector<std::string>{"-", "a b"}));
    EXPECT_NE(runs[0].result.out.find(R"("result":{"level":0.5})"), std::string::npos) << runs[0].result.out;
}

TEST(Examples, AFailingExampleIsAProblem) {
    Tool t;
    const auto problems = runExamples(t.spec, [&](const Values&, Output& out) { return out.finishError(Error{Exit::Busy, "Busy", "", Json::object()}); });
    ASSERT_EQ(problems.size(), 2U);
    EXPECT_EQ(problems[0].rfind("--level 0.5: exit code 4", 0), 0U) << problems[0];
}

TEST(Examples, AResultOutsideTheTableIsAProblem) {
    Tool t;
    const auto problems = runExamples(t.spec, [&](const Values&, Output& out) {
        out.result()["undeclared"] = 1;
        return 0;
    });
    EXPECT_EQ(problems.size(), 2U);
}
