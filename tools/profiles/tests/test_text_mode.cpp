#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "hw_profiles_fake.h"
#include "profiles_spec.h"
#include "rp-cli/testing.h"
#include "rp_hw-profiles.h"
#include "text_mode.h"

using rp::cli::testing::runInProcess;

namespace {

class TextMode : public ::testing::Test {
   protected:
    void SetUp() override { fake::reset(); }
};

// Runs "profiles <args>" through run(spec, ...) in the text mode.
auto runText(const std::vector<std::string>& args) -> rp::cli::testing::RunResult {
    const auto p = profiles::makeProfiles();
    return runInProcess(p.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return profiles::dispatch(p, v, out); });
}

}  // namespace

TEST(Spec, TableIsValid) {
    const auto problems = profiles::makeProfiles().spec.validate();
    EXPECT_TRUE(problems.empty()) << problems.front();
}

TEST(Spec, EveryLegacyKeyIsAChoice) {
    const auto spec = profiles::makeProfiles().spec;
    const auto* value = spec.findAction("value");
    ASSERT_NE(value, nullptr);
    EXPECT_EQ(value->args().front().choices, profiles::legacyKeyNames());
    EXPECT_EQ(spec.findAction("write")->args().front().choices, profiles::userKeys());
}

// The forms the OS scripts use, byte for byte (values of the fake: a 125-14 v1.1).
TEST_F(TextMode, ScriptForms) {
    struct Case {
        std::vector<std::string> args;
        std::string out;
    };
    const std::vector<Case> cases = {
        {{"-f"}, "z10_125\n"},
        {{"-i"}, "2\n"},
        {{"-n"}, "STEMlab 125-14 v1.1\n"},
        {{"-c"}, "1\n"},
        {{"-v", "e3"}, "0\n"},
        {{"-v", "osc_rate"}, "125000000\n"},
        {{"-v", "fast_adc_bits"}, "14\n"},
        {{"-v", "fast_adc_fs"}, "1.000000\n"},
        {{"-v", "fast_dac_fs"}, "1.000000\n"},
        {{"-v", "is_dac_50ohm"}, "0\n"},
        {{"-v", "is_daisy_clock_sync"}, "1\n"},
        {{"-v", "gpio_n"}, "8\n"},
        {{"-v", "gpio_p"}, "8\n"},
        {{"-v", "e3_gpio"}, "0\n"},
        {{"-v", "e3_qspi"}, "0\n"},
        {{"-p"}, "PROFILE OF THE BOARD\n"},
        {{"-pa"}, "ALL PROFILES\n"},
        {{"-t", "fast,board"}, "TABLE fast,board\n"},
    };
    for (const auto& c : cases) {
        const auto r = runText(c.args);
        EXPECT_EQ(r.exitCode, 0) << c.args.front();
        EXPECT_EQ(r.out, c.out) << c.args.front();
        EXPECT_EQ(r.err, "") << c.args.front();
    }
}

TEST_F(TextMode, LongFormsAreTheSame) {
    EXPECT_EQ(runText({"--fpga"}).out, "z10_125\n");
    EXPECT_EQ(runText({"--value", "osc_rate"}).out, "125000000\n");
}

TEST_F(TextMode, FailingGettersKeepTheOldStdoutAndCodes) {
    fake::state().failing = {"rp_HPGetFPGAVersion", "rp_HPGetModelName", "rp_HPGetIsValidEepromModel", "rp_HPGetBaseSpeedHz"};
    fake::state().modelError = RP_HP_ERE;
    struct Case {
        std::vector<std::string> args;
        std::string out;
        int code;
    };
    const std::vector<Case> cases = {
        {{"-f"}, "undefined\n", RP_HP_EU},
        {{"-n"}, " [Error]\n", RP_HP_EU},
        {{"-c"}, "[ERROR] Error check mode\n", RP_HP_EU},
        {{"-i"}, "-1\n", RP_HP_ERE},
        {{"-v", "osc_rate"}, "[Error]\n", 6},  // before: 1
    };
    for (const auto& c : cases) {
        const auto r = runText(c.args);
        EXPECT_EQ(r.out, c.out) << c.args.front();
        EXPECT_EQ(r.exitCode, c.code) << c.args.front();
        EXPECT_NE(r.err.find("profiles: error: "), std::string::npos) << c.args.front() << ": the reason also on stderr";
    }
}

TEST_F(TextMode, QuietHidesTheStderrCopy) {
    fake::state().failing = {"rp_HPGetFPGAVersion"};
    const auto r = runText({"-f", "--quiet"});
    EXPECT_EQ(r.out, "undefined\n");
    EXPECT_EQ(r.err, "");
}

TEST_F(TextMode, NoActionPrintsHelpAndExits1) {
    const auto r = runText({});
    EXPECT_EQ(r.exitCode, 1);
    EXPECT_EQ(r.out.rfind("Usage: profiles [ACTION] [OPTIONS]", 0), 0u);
}

TEST_F(TextMode, HelpAndVersion) {
    const auto help = runText({"-h"});
    EXPECT_EQ(help.exitCode, 0);
    EXPECT_NE(help.out.find("-v, --value KEY"), std::string::npos) << help.out;
    EXPECT_EQ(runText({"--version"}).out.rfind("profiles ", 0), 0u);
}

TEST_F(TextMode, FixedDefectsOfTheOldParsing) {
    // before: -w/-r without arguments printed the usage and exited 0
    for (const std::vector<std::string>& args : {std::vector<std::string>{"-w"}, std::vector<std::string>{"-w", "fast_adc_rate"}, std::vector<std::string>{"-r"}}) {
        const auto r = runText(args);
        EXPECT_EQ(r.exitCode, 2) << args.size();
        EXPECT_EQ(r.out, "");
        EXPECT_NE(r.err.find("Missing argument"), std::string::npos) << r.err;
    }
    // before: std::stoi threw and the tool crashed
    auto r = runText({"-w", "fast_adc_rate", "abc"});
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_TRUE(fake::state().user.empty());
    // before: a prefix worked (-pxyz as -p, -file as -f)
    r = runText({"-pxyz"});
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_EQ(r.out, "");
    r = runText({"-file"});
    EXPECT_EQ(r.exitCode, 2);
    // before: an unknown key printed the usage and exited 1
    r = runText({"-v", "foo"});
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_NE(r.err.find("not one of the choices"), std::string::npos) << r.err;
    // two actions at once: before, the first one won
    EXPECT_EQ(runText({"-f", "-n"}).exitCode, 2);
}

TEST_F(TextMode, WriteAndRemove) {
    EXPECT_EQ(runText({"-w", "fast_adc_rate", "100000000"}).exitCode, 0);
    EXPECT_EQ(fake::state().user["fast_adc_rate"], 100000000u);
    EXPECT_EQ(runText({"-r", "fast_adc_rate"}).exitCode, 0);
    EXPECT_TRUE(fake::state().user.empty());
    fake::state().writeError = RP_HP_EU;
    const auto r = runText({"-w", "fast_adc_rate", "5"});
    EXPECT_EQ(r.exitCode, RP_HP_EU);
    EXPECT_EQ(r.out, "Error write\n");
}

TEST_F(TextMode, PrintKeepsTheLibraryCode) {
    fake::state().failing = {"rp_HPPrint"};
    EXPECT_EQ(runText({"-p"}).exitCode, RP_HP_EU);
}
