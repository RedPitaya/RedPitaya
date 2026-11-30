#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "rp-cli/describe.h"
#include "rp-cli/testing.h"
#include "rp-cli/version.h"

using namespace rp::cli;
using rp::cli::testing::checkDescribe;
using rp::cli::testing::runInProcess;

namespace {

auto sampleSpec() -> ToolSpec {
    ToolSpec s("acquire", "Capture samples");
    s.option("size").shortName('s').alias("-S").type(Type::UInt).unit("samples").range({1, 16384}).def(uint64_t{1024}).positional(0).help("Samples");
    s.option("level").type(Type::Float).unit("V").range({-1, 1}).def(-0.5).help("Level");
    s.option("mode").type(Type::Enum).choices({"fast", "slow"}).def(std::string("fast")).group("Mode").help("Mode");
    s.option("dc").type(Type::Bool).help("DC");
    s.option("old").alias("-o").deprecated({"3.06", "--mode", "kept for scripts"}).help("Old flag");
    s.option("secret").hidden().help("Hidden");
    s.action("value").alias("-v").alias("--value").arg("key", Type::Enum, "Key").argChoices({"a", "b"}).option("mode").help("Value");
    s.action("write").alias("-w").arg("key", Type::String, "Key").arg("n", Type::Int, "N").argRange({0, 10}).kind(Kind::Destructive).help("Write");
    s.action("legacy").alias("-L").deprecated({"", "-v", ""}).help("Old");
    s.field("channels[].max_v", FieldType::Float, "Maximum").unit("V");
    s.field("value", FieldType::Any, "The value").action("value");
    s.example({"--json 100", "100 samples", true});
    s.exitCodes({Exit::Timeout});
    s.addStandardOptions();
    return s;
}

auto findByName(const Json& list, const std::string& name) -> const Json* {
    for (const auto& item : list.asArray()) {
        if (item.at("name").asString() == name) {
            return &item;
        }
    }
    return nullptr;
}

}  // namespace

TEST(Describe, TopLevel) {
    const Json d = describe(sampleSpec());
    std::vector<std::string> keys;
    for (const auto& [k, v] : d.asObject()) {
        keys.push_back(k);
    }
    EXPECT_EQ(
        keys,
        (std::vector<std::string>{"schema", "tool", "version", "revision", "summary", "description", "model", "actions", "options", "result_fields", "exit_codes", "examples"}));
    EXPECT_EQ(d.at("schema").asString(), "rp-cli-describe/1");
    EXPECT_EQ(d.at("tool").asString(), "acquire");
    EXPECT_EQ(d.at("version").asString(), buildVersion());
    EXPECT_TRUE(d.at("description").isNull());
    EXPECT_TRUE(d.at("model").isNull());
}

TEST(Describe, StructureFitsTheSchema) {
    const auto problems = checkDescribe(describe(sampleSpec()));
    EXPECT_TRUE(problems.empty()) << problems.front();
    ToolSpec minimal("m", "Minimal");
    minimal.addStandardOptions();
    EXPECT_TRUE(checkDescribe(describe(minimal)).empty());
}

TEST(Describe, Options) {
    const Json d = describe(sampleSpec());
    const Json* size = findByName(d.at("options"), "size");
    ASSERT_NE(size, nullptr);
    EXPECT_EQ(toString(size->at("forms")), R"(["-s","--size","-S"])");
    EXPECT_EQ(size->at("type").asString(), "uint");
    EXPECT_EQ(size->at("unit").asString(), "samples");
    EXPECT_EQ(toString(size->at("minimum")), "1");
    EXPECT_EQ(toString(size->at("maximum")), "16384");
    EXPECT_EQ(toString(size->at("default")), "1024");
    EXPECT_EQ(toString(size->at("positional")), "0");
    EXPECT_TRUE(size->at("enum").isNull());
    EXPECT_EQ(size->at("kind").asString(), "read");
    const Json* mode = findByName(d.at("options"), "mode");
    EXPECT_EQ(toString(mode->at("enum")), R"(["fast","slow"])");
    EXPECT_EQ(toString(mode->at("default")), R"("fast")");
    EXPECT_EQ(mode->at("group").asString(), "Mode");
    EXPECT_EQ(toString(findByName(d.at("options"), "level")->at("default")), "-0.5");
    EXPECT_TRUE(findByName(d.at("options"), "dc")->at("default").isNull());
    EXPECT_EQ(findByName(d.at("options"), "secret"), nullptr);  // hidden
    const Json* json = findByName(d.at("options"), "json");
    ASSERT_NE(json, nullptr);
    EXPECT_TRUE(json->at("standard").asBool());
    EXPECT_NE(findByName(d.at("options"), "describe"), nullptr);
}

TEST(Describe, Deprecation) {
    const Json d = describe(sampleSpec());
    EXPECT_EQ(toString(findByName(d.at("options"), "old")->at("deprecated")), R"({"since":"3.06","replacement":"--mode","note":"kept for scripts"})");
    EXPECT_EQ(toString(findByName(d.at("actions"), "legacy")->at("deprecated")), R"({"since":null,"replacement":"-v","note":null})");
    EXPECT_TRUE(findByName(d.at("options"), "size")->at("deprecated").isNull());
}

TEST(Describe, Actions) {
    const Json d = describe(sampleSpec());
    const Json* value = findByName(d.at("actions"), "value");
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(toString(value->at("forms")), R"(["-v","--value"])");
    EXPECT_EQ(toString(value->at("options")), R"(["mode"])");
    EXPECT_EQ(toString(value->at("args")), R"([{"name":"key","type":"enum","required":true,"variadic":false,"minimum":null,"maximum":null,"enum":["a","b"],"help":"Key"}])");
    const Json* write = findByName(d.at("actions"), "write");
    EXPECT_EQ(write->at("kind").asString(), "destructive");
    EXPECT_TRUE(write->at("options").isNull());  // every option applies
    EXPECT_EQ(toString(write->at("args").at(size_t{1}).at("maximum")), "10");
}

TEST(Describe, ResultFieldsExamplesExitCodes) {
    const Json d = describe(sampleSpec());
    EXPECT_EQ(toString(d.at("result_fields")),
              R"([{"path":"channels[].max_v","type":"float","unit":"V","nullable":false,"action":null,"help":"Maximum"},)"
              R"({"path":"value","type":"any","unit":null,"nullable":false,"action":"value","help":"The value"}])");
    EXPECT_EQ(toString(d.at("examples")), R"([{"args":"--json 100","help":"100 samples","runnable_on_mock":true}])");
    std::vector<int> codes;
    for (const auto& c : d.at("exit_codes").asArray()) {
        codes.push_back(static_cast<int>(c.at("code").asInt()));
    }
    EXPECT_EQ(codes, (std::vector<int>{0, 1, 2, 3, 5, 9, 10, 130}));      // the library's and E_TIMEOUT
    EXPECT_TRUE(d.at("exit_codes").at(size_t{0}).at("remedy").isNull());  // OK has none
}

TEST(Describe, ValueToJson) {
    EXPECT_EQ(toString(valueToJson(Value{})), "null");
    EXPECT_EQ(toString(valueToJson(Value{true})), "true");
    EXPECT_EQ(toString(valueToJson(Value{int64_t{-3}})), "-3");
    EXPECT_EQ(toString(valueToJson(Value{uint64_t{3}})), "3");
    EXPECT_EQ(toString(valueToJson(Value{2.5})), "2.5");
    EXPECT_EQ(toString(valueToJson(Value{std::string("x")})), R"("x")");
}

TEST(Describe, CheckerFindsProblems) {
    Json d = describe(sampleSpec());
    d["schema"] = "other";
    d["extra"] = 1;
    d["options"].pushBack(Json::object());
    const auto problems = checkDescribe(d);
    const auto has = [&](const std::string& part) {
        return std::any_of(problems.begin(), problems.end(), [&](const std::string& p) { return p.find(part) != std::string::npos; });
    };
    EXPECT_TRUE(has("schema: is not rp-cli-describe/1"));
    EXPECT_TRUE(has("extra: is not allowed"));
    EXPECT_TRUE(has(".name: is missing"));
}

TEST(Describe, ValidateResultFieldsAndExamples) {
    ToolSpec s("t", "T");
    s.action("a").alias("-a").help("A");
    s.field("Bad.Path", FieldType::Int, "X");
    s.field("y", FieldType::Int, "Y").action("nope");
    s.field("z", FieldType::Int, "");
    s.field("w", FieldType::Int, "W");
    s.field("w", FieldType::Int, "W of a").action("a");
    s.example({"-a", "", false});
    const auto problems = s.validate();
    const auto has = [&](const std::string& part) {
        return std::any_of(problems.begin(), problems.end(), [&](const std::string& p) { return p.find(part) != std::string::npos; });
    };
    EXPECT_TRUE(has("result field 'Bad.Path': the path must be"));
    EXPECT_TRUE(has("unknown action 'nope'"));
    EXPECT_TRUE(has("result field 'z' has no help"));
    EXPECT_TRUE(has("'w' is declared for every action and for 'a'"));
    EXPECT_TRUE(has("example '-a' has no help"));
}

// run(spec): --describe

namespace {
auto body(const Values&, Output& out) -> int {
    out.result()["channels"] = Json::array();  // the declared channels[].max_v, no channel
    return 0;
}
}  // namespace

TEST(RunDescribe, OneLineNoEnvelope) {
    const auto r = runInProcess(sampleSpec(), {"--describe"}, body);
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, toString(describe(sampleSpec())) + "\n");
    EXPECT_EQ(r.err, "");
}

TEST(RunDescribe, SameWithJsonAndWinsOverErrors) {
    const std::string expected = toString(describe(sampleSpec())) + "\n";
    EXPECT_EQ(runInProcess(sampleSpec(), {"--json", "--describe"}, body).out, expected);  // no envelope around it
    const auto r = runInProcess(sampleSpec(), {"--bogus", "--describe"}, body);           // an unknown option does not matter
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, expected);
}

TEST(RunDescribe, DeprecationWarning) {
    const auto text = runInProcess(sampleSpec(), {"-o"}, body);
    EXPECT_EQ(text.exitCode, 0);
    EXPECT_EQ(text.err, "acquire: warning: '-o' is deprecated since 3.06: use --mode\n");
    const auto json = runInProcess(sampleSpec(), {"--json", "--old"}, body);
    EXPECT_NE(
        json.out.find(
            R"("warnings":[{"message":"'--old' is deprecated since 3.06: use --mode","details":{"form":"--old","since":"3.06","replacement":"--mode","note":"kept for scripts"}}])"),
        std::string::npos)
        << json.out;
    const auto action = runInProcess(sampleSpec(), {"-L"}, body);
    EXPECT_EQ(action.err, "acquire: warning: '-L' is deprecated: use -v\n");
}
