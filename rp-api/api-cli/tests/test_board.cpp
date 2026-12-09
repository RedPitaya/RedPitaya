#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <type_traits>

#include "hw_profiles_fake.h"
#include "rp-cli/board.h"
#include "rp-cli/describe.h"
#include "rp-cli/help.h"
#include "rp-cli/testing.h"
#include "rp_hw-profiles.h"

using rp::cli::Exit;
using rp::cli::Range;
using namespace rp::cli::board;

namespace {

// The facts of three models as their profiles in rp-api/api-hw-profiles/src say.
auto stem125_14() -> BoardFacts {
    BoardFacts f;
    f.modelId = STEM_125_14_v1_1;
    f.modelName = "STEMlab 125-14 v1.1";
    f.baseRateHz = 125000000;
    f.adcRateHz = 125000000;
    f.adcChannels = 2;
    f.adcBits = 14;
    f.adcFullScaleV = 1;
    f.adcGainLv = {1, 1, 0, 0};
    f.adcGainHv = {20, 20, 0, 0};
    f.adcLvHv = true;
    f.adcSplitTrigger = true;
    f.adc16BitMode = true;
    f.dacPresent = true;
    f.dacRateHz = 125000000;
    f.dacChannels = 2;
    f.dacOutFullScaleV = {1, 1, 0, 0};
    f.genMinHz = 1;
    f.genMaxHz = 50000000;
    f.slowAdcChannels = 4;
    f.slowAdcFullScaleV = {3.5f, 3.5f, 3.5f, 3.5f};
    f.slowDacChannels = 4;
    f.slowDacFullScaleV = {1.8f, 1.8f, 1.8f, 1.8f};
    f.gpioP = 8;
    f.gpioN = 8;
    f.daisyClock = true;
    f.xStreaming = true;
    return f;
}

auto stem250_12() -> BoardFacts {
    BoardFacts f = stem125_14();
    f.modelId = STEM_250_12_v1_2;
    f.modelName = "SIGNALlab 250-12 v1.2";
    f.baseRateHz = 250000000;
    f.adcRateHz = 250000000;
    f.adcBits = 12;
    f.adcAcDc = true;
    f.dacRateHz = 250000000;
    f.dacOutFullScaleV = {2, 2, 0, 0};
    f.dacGainX5 = true;
    f.dacLoad50Ohm = true;
    f.genMaxHz = 125000000;
    f.extTriggerLevel = true;
    f.extTriggerFullScaleV = 10;
    f.extTriggerSigned = false;
    f.pllControl = true;
    f.gpioP = 10;
    f.gpioN = 9;
    f.xStreaming = false;
    return f;
}

auto sdr122_16() -> BoardFacts {
    BoardFacts f = stem125_14();
    f.modelId = STEM_122_16SDR_v1_1;
    f.modelName = "SDRlab 122-16 v1.1";
    f.baseRateHz = 122880000;
    f.adcRateHz = 122880000;
    f.adcBits = 16;
    f.adcFullScaleV = 0.25f;
    f.adcGainHv = {0, 0, 0, 0};
    f.adcLvHv = false;
    f.adc16BitMode = false;
    f.dacRateHz = 122880000;
    f.genMinHz = 300000;
    f.genMaxHz = 61440000;
    f.gpioP = 11;
    f.gpioN = 11;
    f.daisyClock = false;
    f.xStreaming = false;
    return f;
}

auto stem4in() -> BoardFacts {
    BoardFacts f = stem125_14();
    f.modelId = STEM_125_14_Z7020_4IN_v1_3;
    f.modelName = "STEMlab 125-14 4-Input v1.3";
    f.adcChannels = 4;
    f.adcGainLv = {1, 1, 1, 1};
    f.adcGainHv = {20, 20, 20, 20};
    f.dacPresent = false;
    f.dacRateHz = 0;
    f.dacChannels = 0;
    f.dacOutFullScaleV = {0, 0, 0, 0};
    return f;
}

auto unknown() -> Context {
    return Context::unavailable(rp::cli::Error{Exit::Hw, "rp_HPGetModel failed", {}, rp::cli::Json::object()});
}

auto exitOf(const std::function<void()>& f) -> Exit {
    try {
        f();
    } catch (const rp::cli::CliError& e) {
        return e.error().code;
    }
    return Exit::Ok;
}

auto same(const std::optional<Range>& r, double min, double max) -> bool {
    return r && r->min == min && r->max == max;
}

class BoardLoad : public ::testing::Test {
   protected:
    void SetUp() override { fake::reset(); }
};

}  // namespace

TEST(Board, ModelEnumNamesFollowTheEnum) {
#define CHECK_MODEL(m) EXPECT_EQ(modelEnumName(m), #m)
    CHECK_MODEL(STEM_125_10_v1_0);
    CHECK_MODEL(STEM_125_14_v1_0);
    CHECK_MODEL(STEM_125_14_v1_1);
    CHECK_MODEL(STEM_122_16SDR_v1_0);
    CHECK_MODEL(STEM_122_16SDR_v1_1);
    CHECK_MODEL(STEM_125_14_LN_v1_1);
    CHECK_MODEL(STEM_125_14_Z7020_v1_0);
    CHECK_MODEL(STEM_125_14_Z7020_LN_v1_1);
    CHECK_MODEL(STEM_125_14_Z7020_4IN_v1_0);
    CHECK_MODEL(STEM_125_14_Z7020_4IN_v1_2);
    CHECK_MODEL(STEM_125_14_Z7020_4IN_v1_3);
    CHECK_MODEL(STEM_250_12_v1_0);
    CHECK_MODEL(STEM_250_12_v1_1);
    CHECK_MODEL(STEM_250_12_v1_2);
    CHECK_MODEL(STEM_250_12_120);
    CHECK_MODEL(STEM_250_12_v1_2a);
    CHECK_MODEL(STEM_250_12_v1_2b);
    CHECK_MODEL(STEM_125_14_LN_BO_v1_1);
    CHECK_MODEL(STEM_125_14_LN_CE1_v1_1);
    CHECK_MODEL(STEM_125_14_LN_CE2_v1_1);
    CHECK_MODEL(STEM_125_14_v2_0);
    CHECK_MODEL(STEM_125_14_Pro_v2_0);
    CHECK_MODEL(STEM_125_14_Z7020_Pro_v2_0);
    CHECK_MODEL(STEM_125_14_Z7020_Ind_v2_0);
    CHECK_MODEL(STEM_125_14_Z7020_Pro_v1_0);
    CHECK_MODEL(STEM_125_14_Z7020_LL_v1_1);
    CHECK_MODEL(STEM_65_16_Z7020_LL_v1_1);
    CHECK_MODEL(STEM_125_14_Z7020_LL_v1_2);
    CHECK_MODEL(STEM_125_14_Z7020_TI_v1_3);
    CHECK_MODEL(STEM_65_16_Z7020_TI_v1_3);
    CHECK_MODEL(STEM_125_14_Z7020_4IN_BO_v1_3);
    CHECK_MODEL(STEM_125_14_BO_v2_0);
    CHECK_MODEL(STEM_125_14_Pro_BO_v2_0);
    CHECK_MODEL(STEM_125_14_Z7020_Pro_BO_v2_0);
#undef CHECK_MODEL
    EXPECT_EQ(modelEnumName(STEM_MODEL_COUNT), "");  // a new model needs a name in board.cpp
    EXPECT_EQ(modelEnumName(-1), "");
}

TEST(Board, GeneratorFrequencyIsTheCheckOfLibrp) {
    // gen_setFrequency: [0, DAC rate / 2], not the gen_min/max_speed of the applications
    EXPECT_TRUE(same(genFrequency(Context::fromFacts(stem125_14())), 0, 62.5e6));
    EXPECT_TRUE(same(genFrequency(Context::fromFacts(stem250_12())), 0, 125e6));
    EXPECT_TRUE(same(genFrequency(Context::fromFacts(sdr122_16())), 0, 61.44e6));
    EXPECT_FALSE(genFrequency(Context::fromFacts(stem4in())));
    EXPECT_FALSE(genFrequency(unknown()));
}

TEST(Board, AmplitudeAndOffsetByLoad) {
    const auto c125 = Context::fromFacts(stem125_14());
    const auto c250 = Context::fromFacts(stem250_12());
    EXPECT_TRUE(same(genAmplitude(c125, 1), 0, 1));
    EXPECT_TRUE(same(genAmplitude(c250, 2), 0, 2));
    EXPECT_TRUE(same(genAmplitude(c250, 1, true), 0, 1));
    EXPECT_TRUE(same(genOffset(c250, 1, true), -1, 1));
    EXPECT_FALSE(genAmplitude(Context::fromFacts(stem4in()), 1));
    EXPECT_FALSE(genAmplitude(unknown(), 1));
    EXPECT_EQ(exitOf([&] { genAmplitude(c125, 3); }), Exit::Param);

    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c125, 1, 0.5, -0.5); }), Exit::Ok);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c125, 1, 0.6, 0.5); }), Exit::Range);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c250, 1, 1.5, 0); }), Exit::Ok);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c250, 1, 1.5, 0, true); }), Exit::Range);
    // librp truncates to 1e-5 V: what it accepts must pass here too
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c125, 1, 1.000001, 0); }), Exit::Ok);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c125, 1, 1.00002, 0); }), Exit::Range);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(unknown(), 1, 100, 100); }), Exit::Ok);
    // into 50 Ohm librp doubles both values before the truncation: 1.000006 V is 200001 units > 200000
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c250, 1, 1.000006, 0, true); }), Exit::Range);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c250, 1, 1.000004, 0, true); }), Exit::Ok);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c250, 1, -0.5, -0.5, true); }), Exit::Ok);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(Context::fromFacts(stem4in()), 1, 5, 0); }), Exit::Ok);
    EXPECT_EQ(exitOf([&] { requireAmplitudeAndOffset(c125, 3, 0.1, 0); }), Exit::Param);
    try {
        requireAmplitudeAndOffset(c250, 2, 0.8, 0.3, true);
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().details.at("option").asString(), "amplitude");
        EXPECT_EQ(e.error().details.at("limit").asDouble(), 1.0);
        EXPECT_NE(e.error().message.find("50 Ohm"), std::string::npos) << e.error().message;
    }
}

TEST(Board, AdcInputRange) {
    const auto c125 = Context::fromFacts(stem125_14());
    EXPECT_TRUE(same(adcInputRange(c125, 1), -1, 1));
    EXPECT_TRUE(same(adcInputRange(c125, 2, true), -20, 20));
    const auto sdr = Context::fromFacts(sdr122_16());
    EXPECT_TRUE(same(adcInputRange(sdr, 1), -0.25, 0.25));
    EXPECT_FALSE(adcInputRange(sdr, 1, true));  // no HV on 122-16
    EXPECT_TRUE(same(adcInputRange(Context::fromFacts(stem4in()), 4, true), -20, 20));
    EXPECT_EQ(exitOf([&] { adcInputRange(c125, 3); }), Exit::Param);
    EXPECT_FALSE(adcInputRange(unknown(), 1));
}

TEST(Board, ExtTriggerLevel) {
    EXPECT_TRUE(same(extTriggerLevel(Context::fromFacts(stem250_12())), 0, 10));
    auto signedTrigger = stem250_12();
    signedTrigger.extTriggerSigned = true;
    EXPECT_TRUE(same(extTriggerLevel(Context::fromFacts(signedTrigger)), -10, 10));
    EXPECT_FALSE(extTriggerLevel(Context::fromFacts(stem125_14())));
}

TEST(Board, Decimation) {
    for (uint64_t d : {1u, 2u, 4u, 8u, 16u, 17u, 1000u, 65536u}) {
        EXPECT_TRUE(isDecimation(d)) << d;
    }
    for (uint64_t d : {0u, 3u, 5u, 9u, 15u, 65537u}) {
        EXPECT_FALSE(isDecimation(d)) << d;
    }
    EXPECT_EQ(exitOf([] { requireDecimation(12); }), Exit::Range);
    EXPECT_EQ(exitOf([] { requireDecimation(64); }), Exit::Ok);
    EXPECT_EQ(decimationRange().max, 65536);
    EXPECT_EQ(acqBufferSize().max, 16384);
}

TEST(Board, ChoicesByModel) {
    using V = std::vector<std::string>;
    EXPECT_EQ(adcChannels(Context::fromFacts(stem125_14())), (V{"1", "2"}));
    EXPECT_EQ(adcChannels(Context::fromFacts(stem4in())), (V{"1", "2", "3", "4"}));
    EXPECT_EQ(adcChannels(unknown()), (V{"1", "2", "3", "4"}));
    EXPECT_EQ(dacChannels(Context::fromFacts(stem125_14())), (V{"1", "2"}));
    EXPECT_TRUE(dacChannels(Context::fromFacts(stem4in())).empty());
    EXPECT_EQ(slowAdcChannels(Context::fromFacts(stem125_14())), (V{"0", "1", "2", "3"}));
    // the float of the profile in its short form: 1.8, not 1.7999999523162842 (help, --describe)
    EXPECT_TRUE(same(slowDacRange(Context::fromFacts(stem125_14()), 3), 0, 1.8));
    try {
        slowDacRange(Context::fromFacts(stem125_14()), 4);
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Param);
        EXPECT_EQ(e.error().message, "No slow DAC output 4 on this board model");
        EXPECT_EQ(e.error().details.at("channel").asInt(), 4);
    }
    EXPECT_EQ(exitOf([] { slowDacRange(Context::fromFacts(stem125_14()), -1); }), Exit::Param);
    auto signedDac = stem125_14();
    signedDac.slowDacSigned = {true, false, false, false};
    EXPECT_TRUE(same(slowDacRange(Context::fromFacts(signedDac), 0), -1.8, 1.8));
    EXPECT_TRUE(same(adcInputRange(Context::fromFacts(sdr122_16()), 2), -0.25, 0.25));
    EXPECT_FALSE(slowDacRange(unknown(), 0));

    const auto pins = gpioPins(Context::fromFacts(stem250_12()));
    ASSERT_EQ(pins.size(), 19u);
    EXPECT_EQ(pins.front(), "DIO0_P");
    EXPECT_EQ(pins[9], "DIO9_P");
    EXPECT_EQ(pins.back(), "DIO8_N");
    EXPECT_EQ(gpioPins(unknown()).size(), 22u);
}

TEST(Board, Features) {
    const auto c250 = Context::fromFacts(stem250_12());
    EXPECT_TRUE(hasFeature(c250, Feature::DacGainX5));
    EXPECT_TRUE(hasFeature(c250, Feature::ExtTriggerLevel));
    EXPECT_FALSE(hasFeature(Context::fromFacts(stem125_14()), Feature::DacLoad50Ohm));
    EXPECT_FALSE(hasFeature(unknown(), Feature::Dac));
    EXPECT_EQ(exitOf([&] { requireFeature(c250, Feature::PllControl); }), Exit::Ok);
    EXPECT_EQ(exitOf([] { requireFeature(unknown(), Feature::Dac); }), Exit::Hw);
    try {
        requireFeature(Context::fromFacts(stem4in()), Feature::Dac);
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Unsupported);
        EXPECT_NE(e.error().message.find("4-Input"), std::string::npos) << e.error().message;
        EXPECT_EQ(e.error().details.at("feature").asString(), "dac");
        EXPECT_EQ(e.error().details.at("model_id").asInt(), STEM_125_14_Z7020_4IN_v1_3);
    }
    for (int f = 0; f <= static_cast<int>(Feature::XStreaming); ++f) {
        EXPECT_STRNE(featureName(static_cast<Feature>(f)), "unknown");
    }
}

static_assert(!std::is_default_constructible_v<Context>, "a context comes from a factory");

TEST(Board, UnavailableContext) {
    const auto ctx = unknown();
    EXPECT_FALSE(ctx.available());
    ASSERT_NE(ctx.problem(), nullptr);
    EXPECT_EQ(exitOf([&] { ctx.facts(); }), Exit::Hw);
    EXPECT_EQ(exitOf([&] { ctx.model(); }), Exit::Hw);
    const auto known = Context::fromFacts(stem125_14());
    EXPECT_EQ(known.problem(), nullptr);
    EXPECT_EQ(known.model().id, STEM_125_14_v1_1);
    const auto copy = known;  // shares the facts
    EXPECT_EQ(&copy.facts(), &known.facts());
}

TEST(Board, Versions) {
    const std::string dir = ::testing::TempDir();
    const std::string txt = dir + "/rp_cli_version.txt";
    const std::string os = dir + "/rp_cli_os_version";
    std::ofstream(txt) << "##########\n# Red Pitaya GNU/Linux Ecosystem\n# Version: 2.07-919\n# Build: 919\n# Branch: unify/dev\n";
    std::ofstream(os) << "3.05.78\n";
    const auto v = versionsFrom(txt, os);
    EXPECT_EQ(v.ecosystem.value_or(""), "2.07-919");
    EXPECT_EQ(v.ecosystemBuild.value_or(""), "919");
    EXPECT_EQ(v.os.value_or(""), "3.05.78");
    EXPECT_FALSE(v.tool.empty());
    const auto none = versionsFrom(dir + "/missing1", dir + "/missing2");
    EXPECT_FALSE(none.ecosystem);
    EXPECT_FALSE(none.os);
    const auto j = versionsJson(none);
    EXPECT_TRUE(j.at("os").isNull());
    EXPECT_TRUE(j.at("fpga").isNull());
    EXPECT_EQ(j.at("tool").asString(), none.tool);
    std::remove(txt.c_str());
    std::remove(os.c_str());
}

TEST_F(BoardLoad, FromBoardReadsTheProfile) {
    const auto ctx = Context::fromBoard();
    ASSERT_TRUE(ctx.available()) << (ctx.problem() ? ctx.problem()->message : "");
    const auto& f = ctx.facts();
    EXPECT_EQ(f.modelId, STEM_125_14_v1_1);
    EXPECT_EQ(f.modelName, "STEMlab 125-14 v1.1");
    EXPECT_EQ(f.adcChannels, 2);
    EXPECT_EQ(f.adcGainHv[1], 20.0f);
    EXPECT_EQ(f.adcGainHv[2], 0.0f);
    EXPECT_TRUE(f.dacPresent);
    EXPECT_EQ(f.dacOutFullScaleV[1], 1.0f);
    EXPECT_EQ(f.slowDacFullScaleV[3], 1.1f);
    EXPECT_FALSE(f.slowDacSigned[3]);
    EXPECT_EQ(f.gpioP, 8);
    EXPECT_TRUE(f.xStreaming);
    EXPECT_EQ(f.spectrumMaxHz, 125000000u) << "the value of the fake hw-profiles";
    EXPECT_TRUE(same(genFrequency(ctx), 0, 62.5e6));
    const auto v = versions();
    EXPECT_EQ(v.fpga.value_or(""), "z10_125");
}

TEST_F(BoardLoad, AFailingGetterMakesItUnavailable) {
    fake::state().modelError = RP_HP_ERE;
    auto ctx = Context::fromBoard();
    ASSERT_FALSE(ctx.available());
    EXPECT_EQ(ctx.problem()->code, Exit::Hw);
    EXPECT_EQ(ctx.problem()->details.at("call").asString(), "rp_HPGetModel");
    EXPECT_EQ(ctx.problem()->details.at("hp_name").asString(), "RP_HP_ERE");
    EXPECT_NE(ctx.problem()->remedy.find("profiles -c"), std::string::npos);

    fake::reset();
    fake::state().failing = {"rp_HPGetFastDACOutFullScale"};
    ctx = Context::fromBoard();
    ASSERT_FALSE(ctx.available());
    EXPECT_EQ(ctx.problem()->details.at("call").asString(), "rp_HPGetFastDACOutFullScale(0)");

    fake::reset();
    fake::state().failing = {"rp_HPGetFPGAVersion", "rp_HPGetDTSVersion"};
    const auto v = versions();
    EXPECT_FALSE(v.fpga);
    EXPECT_FALSE(v.dts);
}

// --- the table with the model ------------------------------------------------------------------

namespace {

auto generatorSpec(const Context& ctx) -> rp::cli::ToolSpec {
    using rp::cli::Type;
    rp::cli::ToolSpec spec("gen", "A generator for the tests");
    applyModel(spec, ctx);
    spec.option("freq").type(Type::Float).unit("Hz").range(genFrequency(ctx)).help("Frequency");
    spec.option("amplitude").type(Type::Float).unit("V").range(genAmplitude(ctx, 1)).def(0.5).help("Amplitude");
    spec.option("channel").type(Type::Enum).choices(dacChannels(ctx)).def(std::string("1")).help("Channel");
    spec.addStandardOptions();
    return spec;
}

auto body(const rp::cli::Values&, rp::cli::Output&) -> int {
    return 0;
}

}  // namespace

TEST(BoardSpec, RangesOfTheModelInParseHelpAndDescribe) {
    const auto spec = generatorSpec(Context::fromFacts(stem125_14()));
    EXPECT_TRUE(spec.validate().empty()) << spec.validate().front();
    auto r = rp::cli::testing::runInProcess(spec, {"--freq", "70000000"}, body);
    EXPECT_EQ(r.exitCode, 3) << r.err;
    r = rp::cli::testing::runInProcess(spec, {"--freq", "60000000", "--json"}, body);
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(r.out.find("not known"), std::string::npos);

    const std::string help = rp::cli::renderHelp(spec);
    EXPECT_NE(help.find("Ranges and choices for STEMlab 125-14 v1.1."), std::string::npos) << help;
    EXPECT_NE(help.find("[0..62.5M] (Hz)"), std::string::npos) << help;

    const auto d = rp::cli::describe(spec);
    EXPECT_EQ(d.at("model").at("id").asInt(), STEM_125_14_v1_1);
    EXPECT_EQ(d.at("model").at("name").asString(), "STEMlab 125-14 v1.1");
    EXPECT_TRUE(rp::cli::testing::checkDescribe(d).empty());
}

TEST(BoardSpec, UnknownModelSkipsTheRangesWithAWarning) {
    const auto spec = generatorSpec(unknown());
    EXPECT_TRUE(spec.validate().empty()) << spec.validate().front();
    auto r = rp::cli::testing::runInProcess(spec, {"--freq", "70000000"}, body);
    EXPECT_EQ(r.exitCode, 0) << r.err;
    EXPECT_NE(r.err.find("The board model is not known (rp_HPGetModel failed)"), std::string::npos) << r.err;
    r = rp::cli::testing::runInProcess(spec, {"--json"}, body);
    EXPECT_NE(r.out.find(R"("warnings":[{"message":"The board model is not known (rp_HPGetModel failed): the ranges of the model are not checked","details":{"reason":"rp_HPGetModel failed"}}])"), std::string::npos) << r.out;

    const std::string help = rp::cli::renderHelp(spec);
    EXPECT_NE(help.find("Ranges of the board model are not shown: rp_HPGetModel failed."), std::string::npos) << help;
    const auto d = rp::cli::describe(spec);
    EXPECT_TRUE(d.at("model").isNull());
    EXPECT_TRUE(rp::cli::testing::checkDescribe(d).empty());
    // --help and --describe do not warn: they are not a use of the ranges
    EXPECT_EQ(rp::cli::testing::runInProcess(spec, {"--help"}, body).err, "");
}

TEST(BoardSpec, ADacLessModelHasNoChannelChoices) {
    // a tool gives the DAC options only when the model has a DAC; an empty choice list is a table error
    const auto spec = generatorSpec(Context::fromFacts(stem4in()));
    EXPECT_FALSE(spec.validate().empty());
}

TEST(RequireInRange, TheErrorOfTheParser) {
    EXPECT_EQ(exitOf([] { rp::cli::requireInRange("amplitude", 0.5, Range{0, 1}); }), Exit::Ok);
    try {
        rp::cli::requireInRange("amplitude", 1.5, Range{0, 1}, "with --load 50ohm");
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Range);
        EXPECT_EQ(e.error().message, "Value 1.5 of --amplitude is out of range [0..1] with --load 50ohm");
        EXPECT_EQ(e.error().details.at("option").asString(), "amplitude");
        EXPECT_EQ(e.error().details.at("value").asString(), "1.5");
        EXPECT_EQ(e.error().details.at("range").at("max").asDouble(), 1.0);
        EXPECT_EQ(e.error().details.at("why").asString(), "with --load 50ohm");
    }
}

TEST_F(BoardLoad, ForModelSetsAndClearsTheOverride) {
    const auto ctx = Context::forModel(STEM_250_12_v1_2);
    ASSERT_TRUE(ctx.available());
    EXPECT_EQ(ctx.facts().modelId, STEM_250_12_v1_2);
    EXPECT_EQ(fake::state().modelOverride, -1) << "the override is cleared";
    EXPECT_EQ(fake::state().overrideCalls, 2);
    EXPECT_EQ(Context::fromBoard().facts().modelId, STEM_125_14_v1_1) << "the board again";

    fake::state().failing = {"rp_HPGetFastADCBits"};
    EXPECT_FALSE(Context::forModel(STEM_122_16SDR_v1_1).available());
    EXPECT_EQ(fake::state().modelOverride, -1) << "cleared also when a getter fails";

    const auto bad = Context::forModel(STEM_MODEL_COUNT);
    ASSERT_FALSE(bad.available());
    EXPECT_EQ(bad.problem()->code, Exit::Param);
    EXPECT_EQ(Context::forModel(-1).problem()->code, Exit::Param);
    EXPECT_EQ(modelIds().size(), static_cast<size_t>(STEM_MODEL_COUNT));
    EXPECT_EQ(modelIds().back(), STEM_MODEL_COUNT - 1);
}
