#include <gtest/gtest.h>

#include <algorithm>
#include <sstream>
#include <set>
#include <string>
#include <vector>

#include "hw_profiles_fake.h"
#include "json_mode.h"
#include "profiles_spec.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/testing.h"
#include "rp_hw-profiles.h"
#include "text_mode.h"

using profiles::Failure;
using profiles::findPath;
using profiles::readProfile;
using rp::cli::Json;
using rp::cli::toString;
using rp::cli::testing::runInProcess;

namespace {

class JsonMode : public ::testing::Test {
   protected:
    void SetUp() override { fake::reset(); }
};

// Runs "profiles --json <args>" through run(spec, ...).
auto runJson(std::vector<std::string> args) -> rp::cli::testing::RunResult {
    args.insert(args.begin(), "--json");
    const auto p = profiles::makeProfiles();
    return runInProcess(p.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return profiles::dispatch(p, v, out); });
}

auto contains(const std::string& text, const std::string& part) -> bool {
    return text.find(part) != std::string::npos;
}

}  // namespace

TEST_F(JsonMode, FullProfileSections) {
    std::vector<Failure> failures;
    const Json p = readProfile(profiles::makeProfiles(), failures);
    EXPECT_TRUE(failures.empty());
    std::vector<std::string> keys;
    for (const auto& [key, value] : p.asObject()) {
        keys.push_back(key);
    }
    EXPECT_EQ(keys, (std::vector<std::string>{"board", "fpga", "fast_adc", "fast_dac", "slow_adc", "slow_dac", "ext_trigger", "gpio", "e3", "features", "user_defined"}));
}

TEST_F(JsonMode, FullProfileValuesAndTypes) {
    std::vector<Failure> failures;
    const Json p = readProfile(profiles::makeProfiles(), failures);
    EXPECT_EQ(findPath(p, "board.model_id")->asInt(), STEM_125_14_v1_1);
    EXPECT_EQ(findPath(p, "board.name")->asString(), "STEMlab 125-14 v1.1");
    EXPECT_EQ(findPath(p, "board.zynq")->asString(), "Z7010");
    EXPECT_EQ(findPath(p, "board.ram_mb")->asUInt(), 512u);
    EXPECT_EQ(findPath(p, "board.oscillator_hz")->asUInt(), 125000000u);
    EXPECT_EQ(findPath(p, "fpga.version")->asString(), "z10_125");
    EXPECT_EQ(findPath(p, "fast_adc.channels")->asUInt(), 2u);
    EXPECT_EQ(findPath(p, "fast_adc.bits")->asUInt(), 14u);
    EXPECT_TRUE(findPath(p, "fast_adc.signed")->asBool());
    EXPECT_DOUBLE_EQ(findPath(p, "fast_adc.full_scale_v")->asDouble(), 1.0);
    EXPECT_EQ(toString(*findPath(p, "fast_adc.gain")), R"([{"lv":1,"hv":20},{"lv":1,"hv":20}])");
    EXPECT_EQ(toString(*findPath(p, "fast_dac.out_full_scale_v")), "[1,1]");
    EXPECT_EQ(findPath(p, "fast_dac.gen_max_hz")->asUInt(), 50000000u);
    EXPECT_EQ(findPath(p, "slow_adc")->size(), 4u);
    EXPECT_EQ(toString(findPath(p, "slow_adc")->at(size_t{0})), R"({"bits":12,"signed":false,"full_scale_v":3.5})");
    EXPECT_EQ(toString(findPath(p, "gpio")->at("n")), "8");
}

TEST_F(JsonMode, ProfileFloatsUseShortDecimalForm) {
    std::vector<Failure> failures;
    const Json p = readProfile(profiles::makeProfiles(), failures);
    // 1.1f is 1.10000002384185791015625; the JSON shows what the profile source says
    EXPECT_EQ(toString(findPath(p, "slow_dac")->at(size_t{0}).at("full_scale_v")), "1.1");
}

TEST_F(JsonMode, UserDefinedValues) {
    fake::state().user["fast_adc_rate"] = 100000000;
    std::vector<Failure> failures;
    const Json p = readProfile(profiles::makeProfiles(), failures);
    EXPECT_EQ(toString(*findPath(p, "user_defined.fast_adc_rate")), R"({"default_hz":125000000,"overridden":true,"value_hz":100000000})");
    EXPECT_EQ(toString(*findPath(p, "user_defined.gen_max_speed")), R"({"default_hz":50000000,"overridden":false,"value_hz":50000000})");
    EXPECT_EQ(findPath(p, "user_defined")->size(), 7u);
}

TEST_F(JsonMode, FailingGetterGivesNullAndWarning) {
    fake::state().failing = {"rp_HPGetFastADCBits", "rp_HPGetFastDACOutFullScale", "rp_HPGetSlowADCFullScale"};
    std::vector<Failure> failures;
    const Json p = readProfile(profiles::makeProfiles(), failures);
    EXPECT_TRUE(findPath(p, "fast_adc.bits")->isNull());
    EXPECT_EQ(toString(*findPath(p, "fast_dac.out_full_scale_v")), "[null,null]");
    std::vector<std::string> fields;
    for (const auto& f : failures) {
        fields.push_back(f.field);
        EXPECT_EQ(f.hpCode, RP_HP_EU);
    }
    EXPECT_EQ(fields,
              (std::vector<std::string>{"fast_adc.bits",
                                        "fast_dac.out_full_scale_v[0]",
                                        "fast_dac.out_full_scale_v[1]",
                                        "slow_adc[0].full_scale_v",
                                        "slow_adc[1].full_scale_v",
                                        "slow_adc[2].full_scale_v",
                                        "slow_adc[3].full_scale_v"}));

    const auto r = runJson({});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(contains(r.out, R"("ok":true)"));
    EXPECT_TRUE(contains(r.out, R"({"message":"Cannot read fast_adc.bits from the profile","details":{"field":"fast_adc.bits","hp_code":2}})")) << r.out;
    EXPECT_TRUE(contains(r.err, "profiles: warning: Cannot read fast_adc.bits from the profile"));
}

TEST_F(JsonMode, FailingChannelCountGivesEmptyArrays) {
    fake::state().failing = {"rp_HPGetFastADCChannelsCount"};
    std::vector<Failure> failures;
    const Json p = readProfile(profiles::makeProfiles(), failures);
    EXPECT_TRUE(findPath(p, "fast_adc.channels")->isNull());
    EXPECT_EQ(toString(*findPath(p, "fast_adc.gain")), "[]");
}

TEST_F(JsonMode, ModelErrorIsHwError) {
    fake::state().modelError = RP_HP_ERE;
    const auto r = runJson({});
    EXPECT_EQ(r.exitCode, 6);
    EXPECT_TRUE(contains(r.out, R"("name":"E_HW")"));
    EXPECT_TRUE(contains(r.out, R"("details":{"call":"rp_HPGetModel","hp_code":3})")) << r.out;
    EXPECT_TRUE(contains(r.out, R"("remedy":"Check the model in the EEPROM with 'profiles -c'.")"));
}

TEST_F(JsonMode, NoActionAndPrintAreTheFullProfile) {
    const auto a = runJson({});
    const auto b = runJson({"-p"});
    EXPECT_EQ(a.exitCode, 0);
    EXPECT_TRUE(contains(a.out, R"("result":{"board":{"model_id":2,)"));
    // same result apart from elapsed_s
    EXPECT_EQ(a.out.substr(0, a.out.find("\"elapsed_s\"")), b.out.substr(0, b.out.find("\"elapsed_s\"")));
}

TEST_F(JsonMode, ShortActions) {
    EXPECT_TRUE(contains(runJson({"-f"}).out, R"("result":{"fpga":"z10_125"})"));
    EXPECT_TRUE(contains(runJson({"-n"}).out, R"("result":{"name":"STEMlab 125-14 v1.1"})"));
    EXPECT_TRUE(contains(runJson({"-i"}).out, R"("result":{"model_id":2})"));
    EXPECT_TRUE(contains(runJson({"-c"}).out, R"("result":{"eeprom_valid":true})"));
}

TEST_F(JsonMode, ShortActionErrors) {
    fake::state().failing = {"rp_HPGetFPGAVersion"};
    const auto r = runJson({"-f"});
    EXPECT_EQ(r.exitCode, 6);
    EXPECT_TRUE(contains(r.out, R"("call":"rp_HPGetFPGAVersion")"));
    EXPECT_EQ(runJson({"-f", "extra"}).exitCode, 2);
}

TEST_F(JsonMode, LegacyValueKeysAllResolve) {
    std::vector<Failure> failures;
    const Json p = readProfile(profiles::makeProfiles(), failures);
    for (const auto& k : profiles::legacyKeys()) {
        const Json* v = findPath(p, k.path);
        ASSERT_NE(v, nullptr) << k.key << " -> " << k.path;
        const auto r = runJson({"-v", k.key});
        EXPECT_EQ(r.exitCode, 0) << k.key;
        EXPECT_TRUE(contains(r.out, std::string(R"("result":{"key":")") + k.key + R"(","value":)" + toString(*v) + "}")) << r.out;
    }
    EXPECT_EQ(profiles::legacyKeys().size(), 11u);
}

TEST_F(JsonMode, ValueTypesAreReal) {
    EXPECT_TRUE(contains(runJson({"-v", "fast_adc_bits"}).out, R"("value":14})"));
    EXPECT_TRUE(contains(runJson({"-v", "is_daisy_clock_sync"}).out, R"("value":true})"));
    EXPECT_TRUE(contains(runJson({"-v", "fast_adc_fs"}).out, R"("value":1})"));
}

TEST_F(JsonMode, ValueErrors) {
    const auto unknown = runJson({"-v", "foo"});
    EXPECT_EQ(unknown.exitCode, 2);
    EXPECT_TRUE(contains(unknown.out, R"("details":{"argument":"key","value":"foo","expected":"enum","choices":["osc_rate",)")) << unknown.out;
    EXPECT_EQ(runJson({"-v"}).exitCode, 2);
    fake::state().failing = {"rp_HPGetFastADCBits"};
    const auto failed = runJson({"-v", "fast_adc_bits"});
    EXPECT_EQ(failed.exitCode, 6);
    EXPECT_TRUE(contains(failed.out, R"("field":"fast_adc.bits")"));
}

TEST_F(JsonMode, NoJsonFormForAllProfilesAndTable) {
    for (const std::vector<std::string>& args : {std::vector<std::string>{"-pa"}, std::vector<std::string>{"-t", "fast"}}) {
        const auto r = runJson(args);
        const std::string& action = args.front();
        EXPECT_EQ(r.exitCode, 2) << action;
        EXPECT_TRUE(contains(r.out, "has no JSON form")) << r.out;
    }
}

TEST_F(JsonMode, UnknownActionAndPrefixForms) {
    // exact forms only, in both modes (the old text mode took -pxyz as -p)
    for (const char* action : {"-x", "-pxyz", "-file", "--prints"}) {
        const auto r = runJson({action});
        EXPECT_EQ(r.exitCode, 2) << action;
        EXPECT_TRUE(contains(r.out, R"("name":"E_PARAM")")) << action;
    }
}

TEST_F(JsonMode, WriteAndRemoveUserValue) {
    const auto w = runJson({"-w", "fast_adc_rate", "100000000"});
    EXPECT_EQ(w.exitCode, 0) << w.out;
    EXPECT_TRUE(contains(w.out, R"("result":{"key":"fast_adc_rate","value_hz":100000000,"default_hz":125000000,"overridden":true})")) << w.out;
    EXPECT_EQ(fake::state().user["fast_adc_rate"], 100000000u);

    const auto r = runJson({"-r", "fast_adc_rate"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(contains(r.out, R"("result":{"key":"fast_adc_rate","value_hz":125000000,"default_hz":125000000,"overridden":false})")) << r.out;
}

TEST_F(JsonMode, WriteErrors) {
    EXPECT_EQ(runJson({"-w", "fast_adc_rate"}).exitCode, 2);         // missing value
    EXPECT_EQ(runJson({"-w", "fast_adc_rate", "abc"}).exitCode, 2);  // not a number (the text mode crashes in std::stoi)
    EXPECT_EQ(runJson({"-w", "fast_adc_rate", "12x"}).exitCode, 2);  // trailing garbage
    EXPECT_EQ(runJson({"-w", "fast_adc_rate", "-5"}).exitCode, 3);   // below the range [1..]: E_RANGE
    EXPECT_EQ(runJson({"-w", "osc_rate", "1"}).exitCode, 2);         // not a user-defined key
    EXPECT_EQ(runJson({"-r"}).exitCode, 2);
    EXPECT_TRUE(fake::state().user.empty());
    fake::state().writeError = RP_HP_EU;
    const auto r = runJson({"-w", "fast_adc_rate", "100"});
    EXPECT_EQ(r.exitCode, 6);
    EXPECT_TRUE(contains(r.out, R"("remedy":"Run as root.")"));
}

TEST_F(JsonMode, StdoutIsOneLine) {
    const auto r = runJson({});
    EXPECT_EQ(r.out.find('\n'), r.out.size() - 1);
}

namespace {
// Leaf paths of a JSON value in the declaration form ("a.b[].c").
auto leafPaths(const Json& v, const std::string& path, std::set<std::string>& out) -> void {
    if (v.isObject()) {
        for (const auto& [k, item] : v.asObject()) {
            leafPaths(item, path.empty() ? k : path + "." + k, out);
        }
    } else if (v.isArray()) {
        for (const auto& item : v.asArray()) {
            leafPaths(item, path + "[]", out);
        }
    } else {
        out.insert(path);
    }
}
}  // namespace

TEST_F(JsonMode, DescribeListsExactlyTheFieldsOfTheProfile) {
    const auto p = profiles::makeProfiles();
    std::vector<Failure> failures;
    std::set<std::string> actual;
    leafPaths(readProfile(p, failures), "", actual);
    std::set<std::string> declared;
    for (const auto& f : p.spec.resultFields()) {
        if (f.action == "print") {
            declared.insert(f.path);
        }
    }
    EXPECT_EQ(actual, declared);
    EXPECT_EQ(declared.size(), 79u);  // board 8, fpga 2, fast_adc 15, fast_dac 12, slow 6, ext 3, gpio 2, e3 4, features 6, user 21
    const auto d = rp::cli::describe(p.spec);
    size_t listed = 0;
    for (const auto& f : d.at("result_fields").asArray()) {
        listed += f.at("action").isString() && f.at("action").asString() == "print" ? 1 : 0;
    }
    EXPECT_EQ(listed, declared.size());
}

TEST_F(JsonMode, EveryActionResultMatchesItsDeclaration) {
    // runInProcess checks strictly: a mismatch would be E_INTERNAL (exit 9)
    for (const std::vector<std::string>& args :
         {std::vector<std::string>{}, {"-p"}, {"-f"}, {"-n"}, {"-i"}, {"-c"}, {"-v", "fast_adc_bits"}, {"-v", "e3"}, {"-w", "fast_adc_rate", "100"}, {"-r", "fast_adc_rate"}}) {
        const auto r = runJson(args);
        EXPECT_EQ(r.exitCode, 0) << (args.empty() ? "(none)" : args.front()) << ": " << r.out;
    }
}

// the naming rules of rp-cli (lint.h): snake_case names, the unit as the suffix of a field name
TEST(Spec, FollowsTheNamingRules) {
    const auto problems = rp::cli::lintNames(profiles::makeProfiles().spec);
    EXPECT_TRUE(problems.empty()) << problems.front();
}

// the examples of --describe parse, and the ones a mock board can answer run (on the fake profile)
TEST(Spec, Examples) {
    const auto spec = profiles::makeProfiles().spec;
    const auto problems = rp::cli::checkExamples(spec);
    EXPECT_TRUE(problems.empty()) << problems.front();
    ASSERT_GE(spec.examples().size(), 5u);
    fake::reset();
    for (const auto& e : spec.examples()) {
        if (!e.runnableOnMock) {
            continue;
        }
        std::vector<std::string> args;
        std::istringstream in(e.args);
        for (std::string w; in >> w;) {
            args.push_back(w);
        }
        const auto p = profiles::makeProfiles();
        const auto r = rp::cli::testing::runInProcess(p.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return profiles::dispatch(p, v, out); });
        EXPECT_EQ(r.exitCode, 0) << e.args << ": " << r.err;
    }
    const auto codes = spec.allExitCodes();
    EXPECT_NE(std::find(codes.begin(), codes.end(), rp::cli::Exit::Hw), codes.end());
}
