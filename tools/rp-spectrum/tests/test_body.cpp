// The body of rp-spectrum against the fake board: the peak of a sine, the call
// order, the text, the files, E_BUSY, the timeout.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "bin_lib/bin_file.h"
#include "facts.h"
#include "hw_fake.h"
#include "rp-cli/testing.h"
#include "spectrum_body.h"
#include "spectrum_spec.h"

namespace board = rp::cli::board;
using rp::scope::FakeHw;
using namespace spectest;

namespace {

auto runSpec(FakeHw& hw, const std::vector<std::string>& args) -> rp::cli::testing::RunResult {
    const auto ctx = board::Context::fromFacts(facts125());
    const auto s = spectool::makeSpectrum(ctx);
    return rp::cli::testing::runInProcess(s.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return spectool::run(s, ctx, v, out, hw); });
}

auto number(const std::string& out, const std::string& key) -> double {
    const auto p = out.find("\"" + key + "\":");
    return p == std::string::npos ? NAN : std::strtod(out.c_str() + p + key.size() + 3, nullptr);
}

// 250 kHz at decimation 2 (-M 1M) on input 1, a quarter of it on input 2
auto sine(FakeHw& hw) -> void {
    hw.signal = [](int ch, uint32_t i) {
        const double a = ch == 1 ? 4096 : 1024;
        return static_cast<int16_t>(std::lround(a * std::sin(2 * 3.141592653589793 * 250e3 * (i % 16384) * 2 / 125e6)));
    };
}

}  // namespace

TEST(SpectrumBody, PeakOfASine) {
    FakeHw hw;
    sine(hw);
    const auto r = runSpec(hw, {"-M", "1M", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(number(r.out, "decimation"), 2);
    EXPECT_NEAR(number(r.out, "peak_frequency_hz"), 250e3, 62.5e6 / 16384 * 2) << r.out.substr(0, 600);
    EXPECT_LT(number(r.out, "noise_floor_dbm"), number(r.out, "peak_dbm") - 20);
    EXPECT_LT(hw.index("AcqReset()"), hw.index("AcqStart()"));
    EXPECT_GE(hw.index("AcqSetDecimationFactor(2)"), 0);
    EXPECT_EQ(hw.index("init(true"), -1) << "never a reset of the board";
    EXPECT_EQ(hw.count("Gen"), 0u) << "the generator is not touched";
    EXPECT_EQ(hw.calls.back(), "release()");
}

TEST(SpectrumBody, TextAsTheOldTool) {
    FakeHw hw;
    sine(hw);
    auto r = runSpec(hw, {"-M", "1M", "--count", "2", "--timeout", "1s"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    EXPECT_NE(r.out.find("ch1 peak: "), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("ch2 peak summary: "), std::string::npos) << r.out;
    EXPECT_NE(r.out.find(" Hz, "), std::string::npos);

    r = runSpec(hw, {"-M", "1M", "-C", "--timeout", "1s"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    EXPECT_NE(r.out.find("Frequency (Hz), ch1 (dB), ch2 (dB)\n"), std::string::npos) << r.out.substr(0, 300);

    r = runSpec(hw, {"-M", "1M", "-L", "--timeout", "1s"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    EXPECT_NE(r.out.find("Frequency (Hz), ch1 min (dB), ch1 max (dB), ch2 min (dB), ch2 max (dB)\n"), std::string::npos);
}

TEST(SpectrumBody, CsvAndBinFiles) {
    FakeHw hw;
    sine(hw);
    const std::string csv = hw.root() + "/s.csv";
    auto r = runSpec(hw, {"-M", "1M", "-L", "--out", csv, "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    const auto points = static_cast<size_t>(number(r.out, "points"));
    std::ifstream in(csv);
    std::string head;
    std::getline(in, head);
    EXPECT_EQ(head, "freq_hz,ch1_dbm,ch1_min_dbm,ch1_max_dbm,ch2_dbm,ch2_min_dbm,ch2_max_dbm");
    size_t rows = 0;
    for (std::string line; std::getline(in, line);) {
        ++rows;
    }
    EXPECT_EQ(rows, points);

    const std::string bin = hw.root() + "/s.bin";
    r = runSpec(hw, {"-M", "1M", "--out", bin, "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    bin_lib::FileReader f;
    ASSERT_TRUE(f.open(bin)) << f.error();
    ASSERT_EQ(f.info().channels.size(), 2u);
    EXPECT_EQ(f.samples(0, false), points);

    // bin_freq: channel id 0 holds the frequencies, then the inputs 1 and 2
    const std::string binf = hw.root() + "/f.bin";
    r = runSpec(hw, {"-M", "1M", "--out", binf, "--format", "bin_freq", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"format\":\"bin_freq\""), std::string::npos) << r.out;
    bin_lib::FileReader g;
    ASSERT_TRUE(g.open(binf)) << g.error();
    ASSERT_EQ(g.info().channels.size(), 3u);
    EXPECT_EQ(g.info().channels[0].id, 0);
    EXPECT_EQ(g.info().channels[2].id, 2);
    std::vector<float> fr(points);
    ASSERT_EQ(g.read(0, 0, points, fr.data(), false), points);
    EXPECT_NEAR(fr[0], number(r.out, "first_hz"), 1e-3);
    EXPECT_NEAR(fr[1] - fr[0], number(r.out, "resolution_hz"), 1e-2);
}

TEST(SpectrumBody, BypassOnEveryInput) {
    FakeHw hw;
    const auto ctx = board::Context::fromFacts(facts4in());
    const auto s = spectool::makeSpectrum(ctx);
    const auto r = rp::cli::testing::runInProcess(s.spec, {"-M", "1M", "--json"}, [&](const rp::cli::Values& v, rp::cli::Output& out) { return spectool::run(s, ctx, v, out, hw); });
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(hw.count("AcqSetBypassFilter("), 4u);
    EXPECT_NE(r.out.find("\"channel\":4"), std::string::npos);
}

TEST(SpectrumBody, Errors) {
    FakeHw hw;
    hw.write("tmp/loaded_fpga.inf", "logic");
    auto r = runSpec(hw, {"--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_EQ(hw.index("init("), -1);

    FakeHw hw2;
    hw2.triggers = false;
    r = runSpec(hw2, {"-M", "1M", "--timeout", "50ms", "--json"});
    EXPECT_EQ(r.exitCode, 5) << r.out;
    EXPECT_GT(hw2.index("AcqStop()"), hw2.index("AcqStart()"));

    FakeHw hw3;
    EXPECT_EQ(runSpec(hw3, {"-m", "2M", "-M", "1M", "--json"}).exitCode, 2);
    EXPECT_EQ(runSpec(hw3, {"-C", "--count", "2", "--json"}).exitCode, 2);
}

TEST(SpectrumBody, Examples) {
    FakeHw hw;
    sine(hw);
    const auto ctx = board::Context::fromFacts(facts125());
    const auto s = spectool::makeSpectrum(ctx);
    const auto problems = rp::cli::testing::runExamples(s.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return spectool::run(s, ctx, v, out, hw); });
    EXPECT_TRUE(problems.empty()) << problems.front();
}
