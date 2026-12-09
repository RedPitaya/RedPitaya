#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "hw_profiles_fake.h"
#include "legacy.h"
#include "librp_fake.h"
#include "monitor_body.h"
#include "monitor_spec.h"
#include "rp-cli/describe.h"
#include "rp-cli/json.h"
#include "rp-cli/lease.h"
#include "rp-cli/lint.h"
#include "rp-cli/testing.h"
#include "rp.h"

using rp::cli::testing::runInProcess;
using rp::cli::testing::RunResult;
namespace board = rp::cli::board;

namespace {

// The board of the fakes: hw-profiles (rp-api/api-cli/tests/fakes) is a 125-14 v1.1.
auto facts125() -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = 2;
    f.modelName = "STEMlab 125-14 v1.1";
    f.adcChannels = 2;
    f.dacPresent = true;
    f.dacChannels = 2;
    f.gpioP = 8;
    f.gpioN = 8;
    f.slowAdcChannels = 4;
    f.slowDacChannels = 4;
    f.slowDacFullScaleV = {1.8f, 1.8f, 1.8f, 1.8f};
    return f;
}

// The old usage (no arguments) with argv[0] "monitor" and the version of the test build.
const char* const kUsage =
    "monitor version dev-devbuild\n"
    "\nUsage:\n"
    "\tread addr: address\n"
    "\tread addr: address-count\n"
    "\twrite addr: address value\n"
    "\twrite addr: address w value\n"
    "\tread analog mixed signals: -ams\n"
    "\tShowing graph of analog mixed signals: -ams_graph\n"
    "\tset slow DAC: -sdac AO0 AO1 AO2 AO3 [V]\n"
    "\tClock frequency meter: -c\n"
    "\tPrint fpga version: -f\n"
    "\tPrint DTS version: -d\n"
    "\tPrint model name: -n\n"
    "\tPrint model id: -i\n"
    "\tPrint Housekeeping regset: -ph\n"
    "\tPrint Oscilloscope regset: -posc\n"
    "\tPrint Arbitrary Signal Generator regset: -pasg\n"
    "\tPrint Arbitrary Signal Generator signal from ch1: -pasg_ch1\n"
    "\tPrint Arbitrary Signal Generator signal from ch2: -pasg_ch2\n"
    "\tPrint Analog Mixed Signals regset: -pams\n"
    "\tPrint Daisy Chain regset: -pdaisy\n"
    "\tReserved memory for DMA: -r\n";

// "monitor -ams" on the fakes, byte for byte (VCCDDR(1V5): the 125-14 v1.1 is not a 1V35 model).
const char* const kAmsTable =
    "#ID\tDesc\t\tRaw\tVal\n"
    "0\tTemp(0C-85C)\t0x000009a3\t51.250\n"
    "1\tAI0(0-3.5V)\t0x000003e8\t1.000\n"
    "2\tAI1(0-3.5V)\t0x000005dc\t1.500\n"
    "3\tAI2(0-3.5V)\t0x000007d0\t2.000\n"
    "4\tAI3(0-3.5V)\t0x000009c4\t2.500\n"
    "5\tAI4(5V0)\t0x00000c80\t5.010\n"
    "6\tVCCPINT(1V0)\t0x00000555\t1.000\n"
    "7\tVCCPAUX(1V8)\t0x00000999\t1.800\n"
    "8\tVCCBRAM(1V0)\t0x00000556\t1.001\n"
    "9\tVCCINT(1V0)\t0x00000554\t0.999\n"
    "10\tVCCAUX(1V8)\t0x00000998\t1.799\n"
    "11\tVCCDDR(1V5)\t0x00000800\t1.500\n"
    "12\tAO0(0-1.8V)\t0x00000064\t0.100\n"
    "13\tAO1(0-1.8V)\t0x000000c8\t0.200\n"
    "14\tAO2(0-1.8V)\t0x0000012c\t0.300\n"
    "15\tAO3(0-1.8V)\t0x00000190\t0.400\n";

auto has(const std::string& text, const std::string& part) -> bool {
    return text.find(part) != std::string::npos;
}

class Monitor : public ::testing::Test {
   protected:
    void SetUp() override {
        fake::reset();
        fakerp::reset();
        monitor::setMemPort(&mem);
        char tmpl[] = "/tmp/monitor-lease-XXXXXX";
        root = mkdtemp(tmpl);
        monitor::setLeaseRoot(root);
        unsetenv(board::kLeaseTokenEnv);
    }
    void TearDown() override {
        monitor::setMemPort(nullptr);
        monitor::setLeaseRoot("/");
        unsetenv(board::kLeaseTokenEnv);
        std::filesystem::remove_all(root);
    }

    // The old command line: legacyMain as main() runs it.
    static auto legacy(const std::vector<std::string>& args) -> RunResult {
        return runInProcess("monitor", args, [](int argc, char** argv, rp::cli::Output&) { return monitor::legacyMain(argc, argv); });
    }
    // The new form: run(spec) with the body.
    static auto cli(const std::vector<std::string>& args) -> RunResult {
        const auto ctx = board::Context::fromFacts(facts125());
        const auto m = monitor::makeMonitor(ctx);
        return runInProcess(m.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return monitor::run(m, ctx, v, out); });
    }

    fakerp::FakeMem mem;
    std::string root;
};

}  // namespace

// --- the table ---------------------------------------------------------------------------------

TEST(MonitorSpec, TableNamesExamplesDescribe) {
    for (const auto& ctx : {board::Context::fromFacts(facts125()), board::Context::unavailable({rp::cli::Exit::Hw, "no board", {}, {}})}) {
        const auto spec = monitor::makeMonitor(ctx).spec;
        const auto problems = spec.validate();
        EXPECT_TRUE(problems.empty()) << problems.front();
        const auto names = rp::cli::lintNames(spec);
        EXPECT_TRUE(names.empty()) << names.front();
        const auto examples = rp::cli::checkExamples(spec);
        EXPECT_TRUE(examples.empty()) << examples.front();
        const auto describe = rp::cli::testing::checkDescribe(rp::cli::describe(spec));
        EXPECT_TRUE(describe.empty()) << describe.front();
    }
}

TEST(MonitorSpec, KindsAndOldForms) {
    const auto spec = monitor::makeMonitor(board::Context::fromFacts(facts125())).spec;
    EXPECT_EQ(spec.findAction("write")->kindOf(), rp::cli::Kind::Destructive);
    EXPECT_EQ(spec.findAction("sdac")->kindOf(), rp::cli::Kind::Configure);
    for (const char* a : {"ams", "ams_graph", "clock", "fpga", "dts", "name", "id", "versions", "read", "reserved", "print_house", "print_daisy"}) {
        EXPECT_EQ(spec.findAction(a)->kindOf(), rp::cli::Kind::Read) << a;
    }
    // every old single-dash form is an alias of an action
    for (const char* form : {"-ams", "-ams_graph", "-sdac", "-c", "-f", "-d", "-n", "-i", "-ph", "-posc", "-pasg", "-pasg_ch1", "-pasg_ch2", "-pams", "-pdaisy", "-r"}) {
        bool found = false;
        for (const auto& a : spec.actions()) {
            for (const auto& alias : a.aliases()) {
                found = found || alias == form;
            }
        }
        EXPECT_TRUE(found) << form;
    }
    const auto d = rp::cli::toString(rp::cli::describe(spec));
    EXPECT_TRUE(has(d, R"x("name":"write")x")) << d;
    EXPECT_TRUE(has(d, R"x("kind":"destructive")x")) << d;
}

TEST(MonitorSpec, NewFormOnlyWithDoubleDash) {
    const auto newForm = [](std::vector<std::string> args) {
        args.insert(args.begin(), "monitor");
        std::vector<char*> argv;
        for (auto& a : args) {
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);
        return monitor::isNewForm(static_cast<int>(args.size()), argv.data());
    };
    EXPECT_FALSE(newForm({}));
    EXPECT_FALSE(newForm({"0x40000000"}));
    EXPECT_FALSE(newForm({"0x40000010", "w", "0"}));
    EXPECT_FALSE(newForm({"-ams"}));
    EXPECT_FALSE(newForm({"-sdac", "-0.5"}));
    EXPECT_FALSE(newForm({"-h"}));
    EXPECT_TRUE(newForm({"--json"}));
    EXPECT_TRUE(newForm({"-ams", "--json"}));
    EXPECT_TRUE(newForm({"--describe"}));
    EXPECT_TRUE(newForm({"--read", "0x40000000"}));
}

// --- the old form: byte for byte -----------------------------------------------------------------

TEST_F(Monitor, LegacyNoArguments) {
    const auto r = legacy({});
    EXPECT_EQ(r.exitCode, 1);
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(r.err, kUsage);
}

TEST_F(Monitor, LegacyRegisterRead) {
    mem.words[0x40000004] = 0x1234abcd;
    mem.words[0x40000008] = 0x00c0ffee;
    // getsysinfo.sh, the factory scripts: monitor ADDR
    auto r = legacy({"0x40000008"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "0x00c0ffee\n");
    EXPECT_EQ(r.err, "");
    EXPECT_EQ(mem.mappedBases.back(), 0x40000000u);
    EXPECT_EQ(mem.opens, mem.closes);
    EXPECT_EQ(mem.maps, mem.unmaps);
    // decimal address
    EXPECT_EQ(legacy({"1073741828"}).out, "0x1234abcd\n");
    // ADDR-COUNT
    r = legacy({"0x40000000-3"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "0x40000000 0x00000000\n0x40000004 0x1234abcd\n0x40000008 0x00c0ffee\n");
}

TEST_F(Monitor, LegacyRegisterWrite) {
    // the factory scripts: ADDR VALUE, ADDR w VALUE, decimal and hex values
    for (const auto& args : std::vector<std::vector<std::string>>{{"0x40000010", "0"}, {"0x40000014", "w", "0x0FFF"}, {"0x4000001C", "0x40"}, {"0x40000030", "15"}}) {
        const auto r = legacy(args);
        EXPECT_EQ(r.exitCode, 0) << args.front();
        EXPECT_EQ(r.out, "") << args.front();
        EXPECT_EQ(r.err, "") << args.front();
    }
    EXPECT_EQ(mem.words[0x40000010], 0u);
    EXPECT_EQ(mem.words[0x40000014], 0xfffu);
    EXPECT_EQ(mem.words[0x4000001C], 0x40u);
    EXPECT_EQ(mem.words[0x40000030], 15u);
    EXPECT_EQ(mem.words.count(0x40000018), 0u) << "only the word written";
}

TEST_F(Monitor, LegacyOddFormsAreRejected) {
    // no form matched (before iteration 25: the page of address 0 mapped, exit 0): usage, 1, no /dev/mem
    const std::string err = std::string("Invalid arguments\n") + kUsage;
    for (const auto& args : std::vector<std::vector<std::string>>{{"foo"}, {"-x"}, {"0x40000000", "w"}, {"-5"}, {"0x40000000", "1", "2"}, {"-h"}, {"0x40000010-2", "w", "5"}}) {
        const auto r = legacy(args);
        EXPECT_EQ(r.exitCode, 1) << args.front();
        EXPECT_EQ(r.out, "") << args.front();
        EXPECT_EQ(r.err, err) << args.front();
    }
    EXPECT_EQ(mem.opens, 0);
    EXPECT_EQ(mem.maps, 0);
    EXPECT_TRUE(mem.words.empty());
}

TEST_F(Monitor, LegacyRangeAcrossPages) {
    // before iteration 25 the read wrapped to the start of the first page
    mem.words[0x40001000] = 0x11111111;
    mem.words[0x40000ffc] = 0x22222222;
    auto r = legacy({"0x40000ffc-2"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "0x40000ffc 0x22222222\n0x40001000 0x11111111\n");
    EXPECT_EQ(mem.mappedBases.back(), 0x40000000u);
    EXPECT_EQ(mem.maps, mem.unmaps);
    // past the end of the 32-bit address space
    r = legacy({"0xfffffffc-2"});
    EXPECT_EQ(r.exitCode, 1);
    EXPECT_EQ(r.err, "Range 0xfffffffc-2 is past the end of the address space\n");
    EXPECT_EQ(legacy({"0xfffffffc-1"}).exitCode, 0);
}

TEST_F(Monitor, LegacyFatalTextIsTheOldOne) {
    mem.failOpen = true;
    EXPECT_EXIT(monitor::legacyMain(2, std::vector<char*>{const_cast<char*>("monitor"), const_cast<char*>("0x40000000"), nullptr}.data()), ::testing::ExitedWithCode(1),
                "^Fatal error at line 332, file monitor\\.cpp:int main\\(int, char\\*\\*\\) Error open device\n$");
    mem.failOpen = false;
    mem.failMap = true;
    EXPECT_EXIT(monitor::legacyMain(2, std::vector<char*>{const_cast<char*>("monitor"), const_cast<char*>("0x40000000"), nullptr}.data()), ::testing::ExitedWithCode(1),
                "^Fatal error at line 339, file monitor\\.cpp:int main\\(int, char\\*\\*\\) Error map memory\n$");
}

TEST_F(Monitor, LegacyAms) {
    const auto r = legacy({"-ams"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, kAmsTable);
    EXPECT_EQ(r.err, "");
    // extra words are ignored, as before
    EXPECT_EQ(legacy({"-ams", "extra"}).out, kAmsTable);
    // a channel that fails
    fakerp::state().failing = {"rp_GetPowerVCCINT", "AIN2"};
    const auto f = legacy({"-ams"});
    EXPECT_TRUE(has(f.out, "\n3\tAI2(0-3.5V)\tERROR\tERROR\n")) << f.out;
    EXPECT_TRUE(has(f.out, "\n9\tVCCINT(1V0)\tERROR\tERROR\n")) << f.out;
}

TEST_F(Monitor, LegacyIdentity) {
    struct Case {
        std::string arg, out;
    };
    for (const auto& c : std::vector<Case>{{"-f", "z10_125"}, {"-d", "z10_125"}, {"-n", "STEMlab 125-14 v1.1"}, {"-i", "2"}}) {
        const auto r = legacy({c.arg});
        EXPECT_EQ(r.exitCode, 0) << c.arg;
        EXPECT_EQ(r.out, c.out) << c.arg << ": no newline, as before";
        EXPECT_EQ(r.err, "") << c.arg;
    }
    fake::state().failing = {"rp_HPGetFPGAVersion"};
    const auto r = legacy({"-f"});
    EXPECT_EQ(r.out, "undefined");
    EXPECT_NE(r.exitCode, 0);
}

TEST_F(Monitor, LegacyClockReservedPrinters) {
    auto r = legacy({"-c"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "125000000\n");
    fakerp::state().failing = {"rp_GetFreqCounter"};
    r = legacy({"-c"});
    EXPECT_EQ(r.out, "0\n");
    EXPECT_EQ(r.exitCode, RP_EOMD) << "the librp code, as before";
    fakerp::state().failing.clear();

    r = legacy({"-r"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "Reserved memory:\n\tstart:\t0x1000000 (16777216)\n\tend:\t0x1200000 (18874368)\n\tsize:\t0x200000 (2097152) 2048 kB\n");

    struct Case {
        std::string arg, out;
    };
    for (const auto& c : std::vector<Case>{{"-ph", "rp_PrintHouseRegset\n"},
                                           {"-posc", "rp_PrintOscRegset\n"},
                                           {"-pasg", "rp_PrintAsgRegset\n"},
                                           {"-pasg_ch1", "rp_PrintAsgChannelData 0\n"},
                                           {"-pasg_ch2", "rp_PrintAsgChannelData 1\n"},
                                           {"-pams", "rp_PrintAmsRegset\n"},
                                           {"-pdaisy", "rp_PrintDaisyRegset\n"}}) {
        r = legacy({c.arg});
        EXPECT_EQ(r.exitCode, 0) << c.arg;
        EXPECT_EQ(r.out, c.out) << c.arg;
    }
}

TEST_F(Monitor, LegacySdac) {
    // more than four values: the first four
    auto r = legacy({"-sdac", "1", "0.25", "0", "1.7", "0.9"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "");
    const std::vector<std::pair<unsigned, float>> want = {{0, 1.0f}, {1, 0.25f}, {2, 0.0f}, {3, 1.7f}};
    EXPECT_EQ(fakerp::state().aoutSet, want);
    // a word that is not a number (before iteration 25: 0 V): nothing set, 1
    fakerp::state().aoutSet.clear();
    for (const char* bad : {"abc", "1.0V", ""}) {
        r = legacy({"-sdac", "1", bad});
        EXPECT_EQ(r.exitCode, 1) << bad;
        EXPECT_EQ(r.err, std::string("Invalid voltage: ") + bad + "\n") << bad;
    }
    EXPECT_TRUE(fakerp::state().aoutSet.empty());
    fakerp::state().failing = {"rp_AOpinSetValue"};
    r = legacy({"-sdac", "1"});
    EXPECT_EQ(r.exitCode, 0) << "a failure is only a warning";
    EXPECT_EQ(r.err, "Warning: Failed to set DAC channel 0\n");
}

// --- the new form, text mode: the output of the old form ----------------------------------------

TEST_F(Monitor, NewTextIsTheOldText) {
    struct Case {
        std::vector<std::string> neu, old;
    };
    mem.words[0x40000000] = 7;
    for (const auto& c : std::vector<Case>{{{"--ams"}, {"-ams"}},
                                           {{"-ams", "--verbose"}, {"-ams"}},
                                           {{"--clock"}, {"-c"}},
                                           {{"--fpga"}, {"-f"}},
                                           {{"--dts"}, {"-d"}},
                                           {{"--name"}, {"-n"}},
                                           {{"--id"}, {"-i"}},
                                           {{"--reserved"}, {"-r"}},
                                           {{"--print-house"}, {"-ph"}},
                                           {{"--print-asg-ch2"}, {"-pasg_ch2"}},
                                           {{"--read", "0x40000000"}, {"0x40000000"}},
                                           {{"--read", "0x40000000", "3"}, {"0x40000000-3"}},
                                           {{"--read", "1073741824", "1"}, {"0x40000000-1"}}}) {
        const auto n = cli(c.neu);
        const auto o = legacy(c.old);
        EXPECT_EQ(n.exitCode, o.exitCode) << c.neu.front();
        EXPECT_EQ(n.out, o.out) << c.neu.front();
        EXPECT_EQ(n.err, o.err) << c.neu.front();
    }
}

TEST_F(Monitor, NewTextWriteAndSdac) {
    auto r = cli({"--write", "0x40000030", "0x0F"});
    EXPECT_EQ(r.exitCode, 0) << r.err;
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(mem.words[0x40000030], 0xfu);
    r = cli({"--sdac", "0.5", "1.2"});
    EXPECT_EQ(r.exitCode, 0) << r.err;
    const std::vector<std::pair<unsigned, float>> want = {{0, 0.5f}, {1, 1.2f}};
    EXPECT_EQ(fakerp::state().aoutSet, want);
}

TEST_F(Monitor, NewTextVersions) {
    const auto r = cli({"--versions"});
    EXPECT_EQ(r.exitCode, 0) << r.err;
    EXPECT_TRUE(has(r.out, "fpga:           z10_125\n")) << r.out;
    EXPECT_TRUE(has(r.out, "model name:     STEMlab 125-14 v1.1\n")) << r.out;
    EXPECT_TRUE(has(r.out, "model id:       2\n")) << r.out;
}

TEST_F(Monitor, NewFormChecksTheWindow) {
    auto r = cli({"--read", "0x40000002"});
    EXPECT_EQ(r.exitCode, 2) << "not aligned";
    EXPECT_TRUE(has(r.err, "not 4-byte aligned")) << r.err;
    r = cli({"--read", "0x40000ff8", "3"});
    EXPECT_EQ(r.exitCode, 3) << "crosses the page";
    EXPECT_TRUE(has(r.err, "Read at most 2 words")) << r.err;
    EXPECT_EQ(cli({"--read", "0x40000ff8", "2"}).exitCode, 0);
    EXPECT_EQ(cli({"--read", "0x40000000", "0"}).exitCode, 3);
    EXPECT_EQ(cli({"--read", "0x40000000", "1025"}).exitCode, 3);
    EXPECT_EQ(cli({"--read", "0x100000000"}).exitCode, 3);
    EXPECT_EQ(cli({"--write", "0x40000001", "1"}).exitCode, 2);
    EXPECT_EQ(cli({"--write", "0x40000000"}).exitCode, 2) << "no value";
    EXPECT_EQ(cli({"--write", "0x40000000", "0x100000000"}).exitCode, 3);
    EXPECT_TRUE(mem.words.empty()) << "nothing written";
    EXPECT_EQ(mem.maps, 1) << "only the good read mapped";
}

TEST_F(Monitor, NewTextWithoutActionIsTheHelp) {
    const auto r = cli({"--verbose"});
    EXPECT_EQ(r.exitCode, 1);
    EXPECT_EQ(r.out, "");
    EXPECT_TRUE(has(r.err, "--read")) << r.err;
}

// --- the new form, JSON ----------------------------------------------------------------------------

TEST_F(Monitor, JsonAms) {
    for (const auto& args : std::vector<std::vector<std::string>>{{"--json"}, {"-ams", "--json"}, {"--ams", "--json"}}) {
        fakerp::reset();
        const auto r = cli(args);
        EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
        EXPECT_TRUE(has(r.out, R"x({"schema":"rp-cli/1","tool":"monitor","ok":true,"result":{"channels":[{"id":0,"name":"temp","description":"Temp(0C-85C)","value":51.25,"unit":"C","raw":2467,"ok":true},)x"))
            << r.out;
        EXPECT_TRUE(has(r.out, R"x({"id":11,"name":"vccddr","description":"VCCDDR(1V5)","value":1.5,"unit":"V","raw":2048,"ok":true})x")) << r.out;
        EXPECT_TRUE(has(r.out, R"x({"id":15,"name":"ao3","description":"AO3(0-1.8V)","value":0.4,"unit":"V","raw":400,"ok":true}]})x")) << r.out;
        EXPECT_EQ(fakerp::state().inits, 1);
        EXPECT_EQ(fakerp::state().releases, 1) << "librp released after the readings";
    }
}

TEST_F(Monitor, JsonAmsFailingChannel) {
    fakerp::state().failing = {"rp_GetPowerVCCBRAM"};
    const auto r = cli({"--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"x({"id":8,"name":"vccbram","description":"VCCBRAM(1V0)","value":null,"unit":"V","raw":null,"ok":false})x")) << r.out;
    EXPECT_TRUE(has(r.out, R"x("warnings":[{"message":"Some AMS channels could not be read (null in the result)","details":{"channels":["vccbram"]}}])x")) << r.out;
}

TEST_F(Monitor, JsonInitFails) {
    fakerp::state().initError = RP_EOMD;
    const auto r = cli({"--clock", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_TRUE(has(r.out, R"x("name":"E_HW")x")) << r.out;
    EXPECT_TRUE(has(r.out, "rp_InitReset")) << r.out;
    EXPECT_EQ(fakerp::state().releases, 0);
}

TEST_F(Monitor, JsonClockReservedIdentity) {
    auto r = cli({"-c", "--json"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, R"x("result":{"frequency_hz":125000000})x")) << r.out;
    EXPECT_EQ(fakerp::state().releases, 1);
    fakerp::state().failing = {"rp_GetFreqCounter"};
    r = cli({"--clock", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_TRUE(has(r.out, R"x("call":"rp_GetFreqCounter(&hz)")x")) << r.out;
    EXPECT_EQ(fakerp::state().releases, 2) << "released on an error too";
    fakerp::state().failing.clear();

    r = cli({"--reserved", "--json"});
    EXPECT_TRUE(has(r.out, R"x("result":{"start":16777216,"end":18874368,"size_bytes":2097152})x")) << r.out;
    EXPECT_TRUE(has(cli({"-f", "--json"}).out, R"x("result":{"fpga":"z10_125"})x"));
    EXPECT_TRUE(has(cli({"--dts", "--json"}).out, R"x("result":{"dts":"z10_125"})x"));
    EXPECT_TRUE(has(cli({"-n", "--json"}).out, R"x("result":{"name":"STEMlab 125-14 v1.1"})x"));
    EXPECT_TRUE(has(cli({"-i", "--json"}).out, R"x("result":{"model_id":2})x"));
    fake::state().failing = {"rp_HPGetModelName"};
    r = cli({"-n", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_TRUE(has(r.out, "rp_HPGetModelName")) << r.out;
}

TEST_F(Monitor, JsonVersions) {
    const auto r = cli({"--versions", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"x("fpga":"z10_125","dts":"z10_125","model_name":"STEMlab 125-14 v1.1","model_id":2})x")) << r.out;
}

TEST_F(Monitor, JsonSdac) {
    auto r = cli({"--sdac", "0.5", "1.2", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"x("result":{"outputs":[{"name":"AOUT0","value_v":0.5},{"name":"AOUT1","value_v":1.2}]})x")) << r.out;
    fakerp::reset();
    r = cli({"-sdac", "2.0", "--json"});
    EXPECT_EQ(r.exitCode, 3) << "above the full scale of 1.8 V: " << r.out;
    EXPECT_TRUE(fakerp::state().aoutSet.empty());
    EXPECT_EQ(cli({"--sdac", "0", "0", "0", "0", "0", "--json"}).exitCode, 2) << "five outputs";
    EXPECT_EQ(cli({"--sdac", "--json"}).exitCode, 2) << "no value";
    EXPECT_EQ(cli({"--sdac", "abc", "--json"}).exitCode, 2) << "not a number";
    fakerp::state().failing = {"rp_AOpinSetValue"};
    r = cli({"--sdac", "1", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_TRUE(has(r.out, "AOUT0")) << r.out;
}

TEST_F(Monitor, WriteAndSdacCheckTheLease) {
    const auto taken = board::takeLease("alice", "mcp", "bench", 600, "", root);
    // another owner's lease: E_BUSY, nothing written or set, in both modes
    auto r = cli({"--write", "0x40000030", "1", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_TRUE(has(r.out, "alice")) << r.out;
    r = cli({"--sdac", "0.5", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    r = cli({"--write", "0x40000030", "1"});
    EXPECT_EQ(r.exitCode, 4) << r.err;
    EXPECT_EQ(mem.opens, 0);
    EXPECT_TRUE(fakerp::state().aoutSet.empty());
    // reading is not stopped
    EXPECT_EQ(cli({"--read", "0x40000030", "--json"}).exitCode, 0);
    EXPECT_EQ(cli({"--ams", "--json"}).exitCode, 0);
    // the old forms are not checked (compatibility)
    EXPECT_EQ(legacy({"0x40000030", "2"}).exitCode, 0);
    // the owner's token: allowed
    setenv(board::kLeaseTokenEnv, taken.token.c_str(), 1);
    r = cli({"--write", "0x40000030", "3", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(mem.words[0x40000030], 3u);
    EXPECT_EQ(cli({"--sdac", "0.5", "--json"}).exitCode, 0);
}

TEST_F(Monitor, JsonReadWrite) {
    mem.words[0x40000000] = 0x1;
    mem.words[0x40000004] = 0xffffffff;
    auto r = cli({"--read", "0x40000000", "2", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"x("result":{"registers":[{"address":1073741824,"value":1},{"address":1073741828,"value":4294967295}]})x")) << r.out;
    r = cli({"--write", "0x40000030", "0xAA", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"x("result":{"address":1073741872,"value":170})x")) << r.out;
    EXPECT_EQ(mem.words[0x40000030], 0xaau);
    EXPECT_EQ(mem.opens, mem.closes);
    EXPECT_EQ(mem.maps, mem.unmaps);

    mem.failOpen = true;
    r = cli({"--read", "0x40000000", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_TRUE(has(r.out, "Cannot open /dev/mem")) << r.out;
    mem.failOpen = false;
    mem.failMap = true;
    r = cli({"--write", "0x40000000", "1", "--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_TRUE(has(r.out, "Cannot map 0x40000000")) << r.out;
    EXPECT_EQ(mem.opens, mem.closes) << "closed after a failed map";
}

TEST_F(Monitor, JsonTextOnlyActions) {
    for (const char* form : {"-ams_graph", "-ph", "-posc", "-pasg", "-pasg_ch1", "-pasg_ch2", "-pams", "-pdaisy", "--print-house"}) {
        const auto r = cli({form, "--json"});
        EXPECT_EQ(r.exitCode, 2) << form;
        EXPECT_TRUE(has(r.out, "has no JSON form")) << form << ": " << r.out;
        EXPECT_FALSE(has(r.out, "rp_Print")) << "nothing printed by librp";
    }
}

TEST_F(Monitor, JsonOldPositionalFormsAreErrors) {
    // the old register forms are not mixed with the new flags: --read / --write
    const auto r = cli({"0x40000000", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
    EXPECT_TRUE(mem.mappedBases.empty());
}

TEST_F(Monitor, DescribeAndHelp) {
    auto r = cli({"--describe"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, R"x("schema":"rp-cli-describe/1")x")) << r.out;
    r = cli({"--help"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, "-pasg_ch1")) << r.out;
}

TEST_F(Monitor, Examples) {
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto ctx = board::Context::fromFacts(facts125());
    const auto m = monitor::makeMonitor(ctx);
    const auto problems = rp::cli::testing::runExamples(m.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return monitor::run(m, ctx, v, out); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 5u);
}
