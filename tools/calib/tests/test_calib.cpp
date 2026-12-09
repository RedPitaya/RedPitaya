/**
 * @brief Unit tests of the new form of calib: a fake EEPROM, the real calibration library.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "calib_backup.h"
#include "calib_body.h"
#include "calib_common.h"
#include "calib_report.h"
#include "calib_spec.h"
#include "calib_universal.h"
#include "hw_profiles_fake.h"
#include "rp-cli/describe.h"
#include "rp-cli/testing.h"

// Safety net: no test may open the EEPROM of the build host.
extern "C" FILE* __real_fopen(const char* path, const char* mode);
extern "C" FILE* __wrap_fopen(const char* path, const char* mode) {
    if (path != nullptr && std::strstr(path, "eeprom") != nullptr) {
        std::fprintf(stderr, "calib_tests: refusing to open %s\n", path);
        std::abort();
    }
    return __real_fopen(path, mode);
}

using namespace calibtool;
namespace board = rp::cli::board;

namespace {

struct FakeEeprom {
    std::vector<uint8_t> user, factory;
    int userCode = 0, factoryCode = 0;
};

auto readerOf(const FakeEeprom& e) -> ZoneReader {
    return [&e](bool f) {
        ZoneBytes zb;
        zb.code = f ? e.factoryCode : e.userCode;
        const auto& img = f ? e.factory : e.user;
        if (zb.code == 0) {
            if (img.empty() || img[0] < 1 || img[0] > 6) {
                zb.code = RP_HW_CALIB_EDM;  // as calib_GetEEPROM: unknown pack id
            } else {
                zb.bytes = img;
            }
        }
        return zb;
    };
}

auto setGain(channel_calib_t& c, double g, bool uni) {
    c.gainCalc = g;
    c.calibValue = static_cast<uint32_t>(calibBaseScaleFromVoltage(c.baseScale, uni) * g);
}

template <typename F>
auto uniImage(rp_HPeModels_t model, F modify) -> std::vector<uint8_t> {
    rp_calib_params_t p = getDefaultUniversal(model, false, RP_HW_PACK_ID_V6);
    p.timeStamp = 800000000;
    p.hash_commit = 0x1234abcdULL;
    p.wpCheck = 3;
    modify(p);
    rp_calib_params_universal_t u{};
    EXPECT_TRUE(convertUniversal(model, &p, &u, false));
    const auto* b = reinterpret_cast<const uint8_t*>(&u);
    return std::vector<uint8_t>(b, b + 8 + u.count * 6);
}

template <typename F>
auto v1Image(F modify) -> std::vector<uint8_t> {
    rp_calib_params_t p = getDefault(STEM_125_14_v1_1, false);
    modify(p);
    rp_calib_params_v1_t v{};
    EXPECT_TRUE(convertV1(&p, &v));
    const auto* b = reinterpret_cast<const uint8_t*>(&v);
    return std::vector<uint8_t>(b, b + sizeof(v));
}

// Every set of a 125-14 differs from the defaults (calib values and filters).
auto calibrated(rp_calib_params_t& p) {
    for (int i = 0; i < 2; ++i) {
        setGain(p.fast_adc_1_1[i], 1.02 + 0.01 * i, true);
        p.fast_adc_1_1[i].offset = 12 + i;
        setGain(p.fast_adc_1_20[i], 0.99 - 0.01 * i, true);
        p.fast_adc_1_20[i].offset = -3 - i;
        setGain(p.fast_dac_x1[i], 0.97 + 0.01 * i, true);
        p.fast_dac_x1[i].offset = -5 + i;
        p.fast_adc_filter_1_1[i].aa += 1;
        p.fast_adc_filter_1_20[i].aa += 1;
    }
}

auto facts(int id, const char* name) -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = id;
    f.modelName = name;
    return f;
}

class CalibTest : public ::testing::Test {
   protected:
    void SetUp() override { fake::reset(); }
};

auto sourceOf(const Report& r, const std::string& set, int ch) -> std::string {
    for (size_t i = 0; i < r.sets.size(); ++i) {
        if (r.sets[i].set == set && r.sets[i].channel == ch) {
            return r.setSources[i];
        }
    }
    return "missing";
}

}  // namespace

TEST_F(CalibTest, NewFormOnlyWithDoubleDash) {
    const auto check = [](std::vector<std::string> a) {
        a.insert(a.begin(), "calib");
        std::vector<char*> v;
        for (auto& s : a) v.push_back(s.data());
        return isNewForm(static_cast<int>(a.size()), v.data());
    };
    for (const auto& f : {"-r", "-rv", "-u", "-fu", "-rfv", "-wnm", "-wnmf", "-in", "-inf", "-ine", "-infe", "-h", "--"}) {
        EXPECT_FALSE(check({f})) << f;
    }
    EXPECT_FALSE(check({}));
    EXPECT_TRUE(check({"--json"}));
    EXPECT_TRUE(check({"-r", "--json"}));
    EXPECT_TRUE(check({"--describe"}));
}

TEST_F(CalibTest, UserSameAsFactory) {
    FakeEeprom e;
    e.user = e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "STEMlab 125-14 v1.1", false);
    EXPECT_EQ(r.source, "factory");
    EXPECT_TRUE(r.inUse);
    EXPECT_EQ(r.sameAsFactory, std::optional<bool>(true));
    EXPECT_EQ(r.user.format, std::optional<std::string>("v6_universal_fpga"));
    EXPECT_EQ(r.user.writeCount, std::optional<unsigned>(3));
    EXPECT_TRUE(r.user.timestamp.has_value());
    EXPECT_EQ(r.user.commit, std::optional<std::string>("1234abcd"));
    EXPECT_EQ(sourceOf(r, "adc_lv", 1), "factory");
    EXPECT_EQ(sourceOf(r, "dac_x1", 2), "factory");
    EXPECT_EQ(r.factory.source, std::optional<std::string>("factory"));
    EXPECT_FALSE(r.user.params.empty());
}

TEST_F(CalibTest, UserChangedOneSet) {
    FakeEeprom e;
    e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    e.user = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t& p) {
        calibrated(p);
        p.fast_adc_1_20[1].offset = 7;
    });
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
    EXPECT_EQ(sourceOf(r, "adc_hv", 2), "user");
    EXPECT_EQ(sourceOf(r, "adc_lv", 1), "factory");
    EXPECT_EQ(r.source, "user");
    EXPECT_EQ(r.sameAsFactory, std::optional<bool>(false));
}

TEST_F(CalibTest, UserResetToDefaults) {
    FakeEeprom e;
    e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    e.user = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t&) {});
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
    EXPECT_EQ(r.source, "default");
    EXPECT_EQ(r.user.source, std::optional<std::string>("default"));
}

TEST_F(CalibTest, FilterDisabledCountsAsDefault) {
    FakeEeprom e;
    e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    e.user = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t& p) {
        for (int i = 0; i < 2; ++i) {
            p.fast_adc_filter_1_1[i] = {0, 0, 0, 0xffffff};
            p.fast_adc_filter_1_20[i] = {0, 0, 0, 0xffffff};
        }
    });
    EXPECT_EQ(makeReport(readerOf(e), STEM_125_14_v1_1, "x", false).source, "default");
}

TEST_F(CalibTest, MixedFactoryAndDefault) {
    FakeEeprom e;
    e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    e.user = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t& p) {
        setGain(p.fast_adc_1_1[0], 1.02, true);
        p.fast_adc_1_1[0].offset = 12;
        p.fast_adc_filter_1_1[0].aa += 1;
    });
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
    EXPECT_EQ(sourceOf(r, "adc_lv", 1), "factory");
    EXPECT_EQ(sourceOf(r, "dac_x1", 2), "default");
    EXPECT_EQ(r.source, "mixed");
}

TEST_F(CalibTest, UncalibratedBoardIsDefault) {
    FakeEeprom e;
    e.user = e.factory = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t&) {});
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
    EXPECT_EQ(r.source, "default");
    EXPECT_EQ(r.factory.source, std::optional<std::string>("default"));
}

TEST_F(CalibTest, UnknownUserLayoutGivesDefaults) {
    FakeEeprom e;
    e.user = std::vector<uint8_t>(64, 0xff);
    e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
    EXPECT_FALSE(r.inUse);
    EXPECT_EQ(r.source, "default");
    EXPECT_TRUE(r.user.broken);
    EXPECT_FALSE(r.user.formatId.has_value());
    EXPECT_FALSE(r.warnings.empty());
}

TEST_F(CalibTest, UnreadableUserZoneIsHwError) {
    FakeEeprom e;
    e.userCode = RP_HW_CALIB_ERE;
    e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    try {
        makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
        FAIL();
    } catch (const rp::cli::CliError& err) {
        EXPECT_EQ(err.error().code, rp::cli::Exit::Hw);
    }
}

TEST_F(CalibTest, UnreadableFactoryZoneWarns) {
    FakeEeprom e;
    e.user = uniImage(STEM_125_14_v1_1, calibrated);
    e.factoryCode = RP_HW_CALIB_ERE;
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
    EXPECT_FALSE(r.factory.readable);
    EXPECT_EQ(sourceOf(r, "adc_lv", 1), "user");
    EXPECT_FALSE(r.sameAsFactory.has_value());
    EXPECT_FALSE(r.warnings.empty());
}

TEST_F(CalibTest, OldLayoutUserAgainstConvertedFactory) {
    FakeEeprom e;
    e.user = v1Image([](rp_calib_params_t& p) {
        setGain(p.fast_adc_1_1[0], 1.02, false);
        p.fast_adc_1_1[0].offset = 12;
    });
    e.factory = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t& p) {
        setGain(p.fast_adc_1_1[0], 1.02, true);
        p.fast_adc_1_1[0].offset = 12;
        for (int i = 0; i < 2; ++i) {  // the filters of the old defaults, as a conversion keeps them
            p.fast_adc_filter_1_1[i] = {DEFAULT_1_1_FILT_AA, DEFAULT_1_1_FILT_BB, DEFAULT_1_1_FILT_PP, DEFAULT_1_1_FILT_KK};
            p.fast_adc_filter_1_20[i] = {DEFAULT_1_20_FILT_AA, DEFAULT_1_20_FILT_BB, DEFAULT_1_20_FILT_PP, DEFAULT_1_20_FILT_KK};
        }
    });
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", false);
    EXPECT_EQ(r.user.format, std::optional<std::string>("v1_125_14"));
    EXPECT_TRUE(r.inUse);
    EXPECT_EQ(r.user.params.size(), 29u);
    EXPECT_EQ(r.user.params[0].name, "fe_ch1_fs_g_hi");
    EXPECT_EQ(sourceOf(r, "adc_lv", 1), "factory");
}

TEST_F(CalibTest, OldLayoutOfAnotherModelIsRejected) {
    fake::state().modelOverride = STEM_122_16SDR_v1_1;
    FakeEeprom e;
    e.user = e.factory = v1Image([](rp_calib_params_t&) {});
    const Report r = makeReport(readerOf(e), STEM_122_16SDR_v1_1, "x", false);
    EXPECT_FALSE(r.inUse);
}

TEST_F(CalibTest, Model250HasX5AndAcSets) {
    fake::state().modelOverride = STEM_250_12_v1_2;
    FakeEeprom e;
    e.user = e.factory = uniImage(STEM_250_12_v1_2, [](rp_calib_params_t& p) { setGain(p.fast_dac_x5[0], 1.1, true); });
    const Report r = makeReport(readerOf(e), STEM_250_12_v1_2, "x", false);
    EXPECT_EQ(sourceOf(r, "dac_x5", 1), "factory");
    EXPECT_NE(sourceOf(r, "adc_lv_ac", 2), "missing");
}

TEST_F(CalibTest, FactoryZoneShown) {
    FakeEeprom e;
    e.user = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t&) {});
    e.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const Report r = makeReport(readerOf(e), STEM_125_14_v1_1, "x", true);
    EXPECT_EQ(r.zone, "factory");
    EXPECT_FALSE(r.inUse);
    EXPECT_EQ(r.source, "factory");
}

// --- the body through run() ---------------------------------------------------------------------

namespace {

struct Harness {
    FakeEeprom eeprom;
    std::vector<std::vector<std::string>> legacyCalls;
    int legacyCode = 0;
    board::Context ctx = board::Context::fromFacts(facts(STEM_125_14_v1_1, "STEMlab 125-14 v1.1"));
    calibtool::Calib c = makeCalib(ctx);
    auto body() -> rp::cli::SpecBody {
        return [this](const rp::cli::Values& v, rp::cli::Output& out) {
            Env env{readerOf(eeprom),
                    [this](const std::vector<std::string>& a, bool) {
                        legacyCalls.push_back(a);
                        return legacyCode;
                    },
                    [] { return uint64_t(1765275630); }};  // 2025-12-09T10:20:30Z
            return calibtool::run(c, ctx, env, v, out);
        };
    }
    auto run(const std::vector<std::string>& args) { return rp::cli::testing::runInProcess(c.spec, args, body()); }
};

auto has(const std::string& s, const std::string& part) -> bool {
    return s.find(part) != std::string::npos;
}

}  // namespace

TEST_F(CalibTest, JsonRead) {
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const auto r = h.run({"--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, "\"ok\":true"));
    EXPECT_TRUE(has(r.out, "\"source\":\"factory\""));
    EXPECT_TRUE(has(r.out, "\"in_use\":true"));
    EXPECT_TRUE(has(r.out, "\"name\":\"DAC Ch1 Gain\""));
    EXPECT_TRUE(h.legacyCalls.empty());
}

TEST_F(CalibTest, TextRead) {
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const auto r = h.run({"--read"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, "Shown: user zone, source factory"));
}

TEST_F(CalibTest, DestructiveNeedsYes) {
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    for (const auto& a : {"--write", "--restore", "--factory-reset", "--defaults", "--to-old"}) {
        const auto r = h.run({a, "--json"});
        EXPECT_EQ(r.exitCode, 2) << a;
        EXPECT_TRUE(has(r.out, "--yes")) << r.out;
    }
    EXPECT_TRUE(h.legacyCalls.empty());
}

TEST_F(CalibTest, DestructiveRunsOldForm) {
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const auto r = h.run({"--write", "--yes", "--factory", "--new-format", "--modify", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    ASSERT_EQ(h.legacyCalls.size(), 1u);
    EXPECT_EQ(h.legacyCalls[0], std::vector<std::string>{"-wfnm"});
    EXPECT_TRUE(has(r.out, "\"ran\":\"calib -wfnm\""));
    EXPECT_TRUE(has(r.out, "\"zone\":\"factory\""));
    h.run({"--defaults", "--yes", "--new-format", "--filter-zero", "--format-version", "5", "--json"});
    h.run({"--factory-reset", "--yes", "--json"});
    h.run({"--restore", "--yes", "--json"});
    h.run({"--to-old", "--yes", "--json"});
    ASSERT_EQ(h.legacyCalls.size(), 5u);
    EXPECT_EQ(h.legacyCalls[1][0], "-ine5");
    EXPECT_EQ(h.legacyCalls[2][0], "-d");
    EXPECT_EQ(h.legacyCalls[3][0], "-wb");
    EXPECT_EQ(h.legacyCalls[4][0], "-o");
}

TEST_F(CalibTest, OldFormFailureIsHw) {
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    h.legacyCode = 4;
    const auto r = h.run({"--defaults", "--yes", "--json"});
    EXPECT_EQ(r.exitCode, 6);
    EXPECT_TRUE(has(r.out, "E_HW"));
    EXPECT_TRUE(has(r.out, "\"old_exit_code\":4"));
}

TEST_F(CalibTest, ModifyNeedsNewFormat) {
    Harness h;
    EXPECT_EQ(h.run({"--write", "--yes", "--modify", "--json"}).exitCode, 2);
    EXPECT_TRUE(h.legacyCalls.empty());
}

TEST_F(CalibTest, Examples) {
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const auto problems = rp::cli::testing::runExamples(h.c.spec, h.body());
    EXPECT_TRUE(problems.empty()) << (problems.empty() ? "" : problems[0]);
}

TEST_F(CalibTest, DescribeMarksDestructive) {
    Harness h;
    const auto d = rp::cli::describe(h.c.spec);
    EXPECT_TRUE(rp::cli::testing::checkDescribe(d).empty());
    const std::string s = rp::cli::toString(d);
    EXPECT_TRUE(has(s, "\"destructive\""));
    EXPECT_TRUE(h.c.spec.validate().empty());
}

// --- backup and backup_info ----------------------------------------------------------------------

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        char tmpl[] = "/tmp/it31-calib-test-XXXXXX";
        path = mkdtemp(tmpl);
    }
    ~TempDir() { std::filesystem::remove_all(path); }
    auto file(const char* name) const -> std::string { return (path / name).string(); }
};

auto readFile(const std::string& path) -> std::vector<uint8_t> {
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

auto writeFile(const std::string& path, const std::vector<uint8_t>& bytes) {
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace

TEST_F(CalibTest, Md5AsTheUpdater) {
    EXPECT_EQ(md5Hex(nullptr, 0), "d41d8cd98f00b204e9800998ecf8427e");
    const std::string abc = "abc";
    EXPECT_EQ(md5Hex(reinterpret_cast<const uint8_t*>(abc.data()), abc.size()), "900150983cd24fb0d6963f7d28e17f72");
}

TEST_F(CalibTest, BackupLayoutIsTheOldOne) {
    // [md5 32][model_id 4][name 32][mac 6][pad 6][timestamp 8][zone]
    const uint8_t mac[6] = {0x00, 0x26, 0x32, 0xf0, 0x00, 0x01};
    const std::vector<uint8_t> zone = {6, 1, 2, 3};
    const auto f = makeBackup(STEM_125_14_v1_1, "STEMlab 125-14 v1.1", mac, 0x0102030405060708ULL, zone);
    ASSERT_EQ(f.size(), 88u + zone.size());
    int32_t id = 0;
    std::memcpy(&id, f.data() + 32, 4);
    EXPECT_EQ(id, STEM_125_14_v1_1);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(f.data() + 36)), "STEMlab 125-14 v1.1");
    EXPECT_EQ(std::memcmp(f.data() + 68, mac, 6), 0);
    uint64_t ts = 0;
    std::memcpy(&ts, f.data() + 80, 8);
    EXPECT_EQ(ts, 0x0102030405060708ULL);
    EXPECT_EQ(std::vector<uint8_t>(f.begin() + 88, f.end()), zone);
    EXPECT_EQ(std::string(f.begin(), f.begin() + 32), md5Hex(f.data() + 32, f.size() - 32));
    const auto b = parseBackup(f);
    ASSERT_TRUE(b.has_value());
    EXPECT_TRUE(b->hashValid);
    EXPECT_FALSE(parseBackup(std::vector<uint8_t>(f.begin(), f.begin() + 88)).has_value());
}

TEST_F(CalibTest, BackupNeedsOut) {
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    EXPECT_EQ(h.run({"--backup", "--json"}).exitCode, 2);
}

TEST_F(CalibTest, BackupWritesTheZone) {
    TempDir t;
    Harness h;
    h.eeprom.user = uniImage(STEM_125_14_v1_1, [](rp_calib_params_t&) {});
    h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const std::string path = t.file("user.bin");
    const auto r = h.run({"--backup", "--out", path, "--sha256", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    const auto file = readFile(path);
    ASSERT_EQ(file.size(), kBackupHeadSize + h.eeprom.user.size());
    EXPECT_EQ(std::vector<uint8_t>(file.begin() + kBackupHeadSize, file.end()), h.eeprom.user);
    const auto b = parseBackup(file);
    ASSERT_TRUE(b.has_value());
    EXPECT_TRUE(b->hashValid);
    EXPECT_EQ(formatMac(b->header.mac), "00:26:32:F0:00:01");
    EXPECT_TRUE(has(r.out, "\"created\":\"2025-12-09T10:20:30Z\""));
    EXPECT_TRUE(has(r.out, "\"hash_valid\":true"));
    EXPECT_TRUE(has(r.out, "\"format\":\"v6_universal_fpga\""));
    EXPECT_TRUE(has(r.out, "\"size_bytes\":" + std::to_string(file.size())));
    EXPECT_TRUE(has(r.out, "\"zone\":\"user\""));
    EXPECT_TRUE(h.legacyCalls.empty());

    // an existing file needs --force
    EXPECT_EQ(h.run({"--backup", "--out", path, "--json"}).exitCode, 2);
    // --factory: the factory zone
    ASSERT_EQ(h.run({"--backup", "--factory", "--out", path, "--force", "--json"}).exitCode, 0);
    const auto f2 = readFile(path);
    EXPECT_EQ(std::vector<uint8_t>(f2.begin() + kBackupHeadSize, f2.end()), h.eeprom.factory);
}

TEST_F(CalibTest, BackupOfUnreadableZoneWritesNothing) {
    TempDir t;
    Harness h;
    h.eeprom.userCode = RP_HW_CALIB_ERE;
    h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const std::string path = t.file("x.bin");
    EXPECT_EQ(h.run({"--backup", "--out", path, "--json"}).exitCode, 6);
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST_F(CalibTest, BackupInfo) {
    TempDir t;
    Harness h;
    h.eeprom.user = h.eeprom.factory = uniImage(STEM_125_14_v1_1, calibrated);
    const std::string path = t.file("b.bin");
    ASSERT_EQ(h.run({"--backup", "--out", path, "--json"}).exitCode, 0);
    h.eeprom.userCode = h.eeprom.factoryCode = RP_HW_CALIB_ERE;  // backup_info does not read the EEPROM
    auto r = h.run({"--backup-info", path, "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, "\"hash_valid\":true"));
    EXPECT_TRUE(has(r.out, "\"matches_model\":true"));
    EXPECT_TRUE(has(r.out, "\"matches_mac\":true"));
    EXPECT_TRUE(has(r.out, "\"model\":\"STEMlab 125-14 v1.1\""));
    r = h.run({"--backup-info", path});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, "Board model:   STEMlab 125-14 v1.1"));

    // another board, a damaged file
    const uint8_t other[6] = {1, 2, 3, 4, 5, 6};
    auto f = makeBackup(STEM_250_12_v1_2, "STEMlab 250-12", other, 0, h.eeprom.user);
    f.back() ^= 0xff;
    writeFile(path, f);
    r = h.run({"--backup-info", path, "--json"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, "\"hash_valid\":false"));
    EXPECT_TRUE(has(r.out, "\"matches_model\":false"));
    EXPECT_TRUE(has(r.out, "\"matches_mac\":false"));
    EXPECT_TRUE(has(r.out, "does not match"));

    writeFile(path, std::vector<uint8_t>(40, 0));
    EXPECT_EQ(h.run({"--backup-info", path, "--json"}).exitCode, 2);
    EXPECT_EQ(h.run({"--backup-info", t.file("missing.bin"), "--json"}).exitCode, 10);
}
