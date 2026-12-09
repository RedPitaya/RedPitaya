// The named form of bode on the build host: the table on several models, the choice of the form,
// the frequencies of the sweep (as the old tool computes them), the body against a fake board.

#include <gtest/gtest.h>

#include <csignal>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "bode_body.h"
#include "bode_hw.h"
#include "bode_spec.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/locks.h"
#include "rp-cli/testing.h"
#include "rp-cli/wait.h"

namespace board = rp::cli::board;

namespace {

auto facts125() -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = 2;
    f.modelName = "STEMlab 125-14 v1.1";
    f.adcRateHz = 125000000;
    f.adcChannels = 2;
    f.adcBits = 14;
    f.adcFullScaleV = 1;
    f.adcGainLv = {1, 1, 0, 0};
    f.adcGainHv = {20, 20, 0, 0};
    f.adcLvHv = true;
    f.dacPresent = true;
    f.dacChannels = 2;
    f.dacRateHz = 125000000;
    f.dacOutFullScaleV = {1, 1, 0, 0};
    f.genMinHz = 1;
    f.genMaxHz = 50000000;
    return f;
}

auto facts4in() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 10;
    f.modelName = "STEMlab 125-14 4-Input v1.3";
    f.adcChannels = 4;
    f.dacPresent = false;
    f.dacChannels = 0;
    f.dacRateHz = 0;
    f.dacOutFullScaleV = {0, 0, 0, 0};
    return f;
}

auto facts250() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 13;
    f.modelName = "SIGNALlab 250-12 v1.2";
    f.adcRateHz = 250000000;
    f.adcBits = 12;
    f.adcAcDc = true;
    f.dacRateHz = 250000000;
    f.dacOutFullScaleV = {2, 2, 0, 0};
    f.genMaxHz = 125000000;
    return f;
}

auto facts122() -> board::BoardFacts {
    auto f = facts125();
    f.modelId = 3;
    f.modelName = "SDRlab 122-16 v1.0";
    f.adcRateHz = 122880000;
    f.dacRateHz = 122880000;
    f.genMinHz = 300000;
    f.genMaxHz = 61440000;
    return f;
}

// The Bode analyzer of a fake board: a first-order low pass at 10 kHz (gain and phase), a
// calibration of +1 dB and +2 deg if "read", every call recorded, its own file tree.
class FakeBodeHw final : public bodetool::BodeHw {
   public:
    FakeBodeHw() {
        static int count = 0;
        m_root = (std::filesystem::temp_directory_path() / ("bode_fake_" + std::to_string(::getpid()) + "_" + std::to_string(++count))).string();
        std::filesystem::remove_all(m_root);
        const std::string header = "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n";
        write("tmp/loaded_fpga.inf", "v0.94");
        write("configfs/device-tree/overlays/Full/status", "applied\n");
        write("opt/redpitaya/fpga/z10_125/v0.94/fpga.bin", "");
        write("proc/net/tcp", header);
        write("proc/net/tcp6", header);
        write("proc/locks", "");
        std::filesystem::create_directories(std::filesystem::path(m_root) / "run/redpitaya");
    }
    ~FakeBodeHw() override {
        std::error_code ec;
        std::filesystem::remove_all(m_root, ec);
    }
    auto write(const std::string& relative, const std::string& text) const -> void {
        const auto p = std::filesystem::path(m_root) / relative;
        std::filesystem::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    auto root() const -> std::string override { return m_root; }

    auto readCalibration() -> bool override {
        calls.push_back("readCalibration()");
        m_calibrated = hasCalibration;
        return hasCalibration;
    }
    auto resetCalibration() -> void override {
        calls.push_back("resetCalibration()");
        written.clear();
    }
    auto writeCalibration(float freq, float gainDb, float phaseDeg) -> int override {
        written.push_back({freq, gainDb, phaseDeg});
        return 0;
    }
    auto calibGain(float, float gainDb) -> float override { return m_calibrated ? gainDb - 1.0f : gainDb; }
    auto calibPhase(float, float phaseDeg) -> float override { return m_calibrated ? phaseDeg - 2.0f : phaseDeg; }
    auto init() -> int override {
        calls.push_back("init()");
        return initCode;
    }
    auto release() -> void override { calls.push_back("release()"); }
    auto measure(float amplitude, float offset, int periods, float freq, float probe, float* gainDb, float* phaseDeg) -> bool override {
        std::ostringstream s;
        s << "measure(" << amplitude << ", " << offset << ", " << periods << ", " << freq << ", " << probe << ")";
        calls.push_back(s.str());
        ++measured;
        if (onMeasure) {
            onMeasure(measured);
        }
        const double x = freq / 10e3;
        *gainDb = static_cast<float>(-10 * std::log10(1 + x * x)) + static_cast<float>(measured % 2) * noise;
        *phaseDeg = static_cast<float>(-std::atan(x) * 180 / M_PI);
        return invalid.count(static_cast<int>(std::lround(freq))) == 0;
    }
    auto outputOff() -> void override { calls.push_back("outputOff()"); }

    auto index(const std::string& call) const -> long {
        for (size_t i = 0; i < calls.size(); ++i) {
            if (calls[i] == call) {
                return static_cast<long>(i);
            }
        }
        return -1;
    }
    auto count(const std::string& prefix) const -> size_t {
        size_t n = 0;
        for (const auto& c : calls) {
            n += c.rfind(prefix, 0) == 0 ? 1 : 0;
        }
        return n;
    }

    struct Calib {
        float freq, gain, phase;
    };
    std::vector<std::string> calls;
    std::vector<Calib> written;
    std::set<int> invalid;  // frequencies (Hz, rounded) whose measurement is not a number
    bool hasCalibration = false;
    int initCode = 0;
    int measured = 0;
    float noise = 0;
    std::function<void(int)> onMeasure;

   private:
    std::string m_root;
    bool m_calibrated = false;
};

auto runBode(FakeBodeHw& hw, const std::vector<std::string>& args, const board::BoardFacts& f = facts125()) -> rp::cli::testing::RunResult {
    const auto ctx = board::Context::fromFacts(f);
    const auto b = bodetool::makeBode(ctx);
    return rp::cli::testing::runInProcess(b.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return bodetool::run(b, ctx, v, out, hw); });
}

// the number after the n-th "key": in `text`
auto number(const std::string& text, const std::string& key, int nth = 0) -> double {
    size_t p = 0;
    for (int i = 0; i <= nth; ++i) {
        p = text.find("\"" + key + "\":", i == 0 ? 0 : p + 1);
        if (p == std::string::npos) {
            return NAN;
        }
    }
    return std::strtod(text.c_str() + p + key.size() + 3, nullptr);
}

// the string value of the first "key"
auto text(const std::string& out, const std::string& key) -> std::string {
    const auto p = out.find("\"" + key + "\":\"");
    if (p == std::string::npos) {
        return "<none>";
    }
    const auto b = p + key.size() + 4;
    return out.substr(b, out.find('"', b) - b);
}

// the "points" array of the envelope
auto pointsOf(const std::string& out) -> std::string {
    const auto p = out.find("\"points\":[");
    if (p == std::string::npos) {
        return {};
    }
    return out.substr(p, out.find(']', p) - p + 1);
}

auto occurrences(const std::string& text, const std::string& what) -> size_t {
    size_t n = 0;
    for (size_t p = text.find(what); p != std::string::npos; p = text.find(what, p + 1)) {
        ++n;
    }
    return n;
}

// The frequency computation of the old tool, as it is written there (bode.cpp).
auto oldFrequencies(double start_frequency, double end_frequency, unsigned int steps, unsigned int scale_type) -> std::vector<float> {
    double a = 0, b, c = 0;
    float freq_step = 0;
    if (scale_type) {
        b = log10f(end_frequency);
        a = log10f(start_frequency);
        c = (b - a) / (steps - 1);
    } else {
        freq_step = (static_cast<float>(end_frequency) - static_cast<float>(start_frequency)) / (steps - 1);
    }
    float old_freq = start_frequency;
    std::vector<float> v;
    for (int cur_step = 0; steps > 0; --steps, ++cur_step) {
        float current_freq = 0.;
        if (scale_type) {
            current_freq = pow(10.f, c * cur_step + a);
        } else {
            current_freq = static_cast<float>(old_freq) + freq_step * cur_step;
        }
        v.push_back(current_freq);
    }
    return v;
}

}  // namespace

TEST(BodeSpec, EveryModelTableIsValid) {
    for (const auto& f : {facts125(), facts250(), facts4in(), facts122()}) {
        const auto b = bodetool::makeBode(board::Context::fromFacts(f));
        EXPECT_TRUE(b.spec.validate().empty()) << f.modelName << ": " << b.spec.validate().front();
        const auto lint = rp::cli::lintNames(b.spec);
        EXPECT_TRUE(lint.empty()) << f.modelName << ": " << lint.front();
        const auto ex = rp::cli::checkExamples(b.spec);
        EXPECT_TRUE(ex.empty()) << f.modelName << ": " << ex.front();
        EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(b.spec)).empty()) << f.modelName;
    }
}

TEST(BodeSpec, RangeByModel) {
    auto r = bodetool::sweepRange(board::Context::fromFacts(facts125()));
    ASSERT_TRUE(r);
    EXPECT_EQ(r->min, 1);
    EXPECT_EQ(r->max, 62.5e6);
    r = bodetool::sweepRange(board::Context::fromFacts(facts250()));
    EXPECT_EQ(r->min, 2) << "8 periods of 1 Hz do not fit into 16384 samples at 250 MHz / 65536";
    EXPECT_EQ(r->max, 125e6);
    EXPECT_EQ(bodetool::sweepRange(board::Context::fromFacts(facts122()))->min, 300e3);
    EXPECT_FALSE(bodetool::sweepRange(board::Context::fromFacts(facts4in())));
}

TEST(BodeSpec, NamedForm) {
    const auto named = [](std::vector<std::string> args) {
        args.insert(args.begin(), "bode");
        std::vector<char*> argv;
        for (auto& a : args) {
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);
        return bodetool::isNamedForm(static_cast<int>(args.size()), argv.data());
    };
    EXPECT_FALSE(named({}));
    EXPECT_FALSE(named({"1", "1", "0", "1", "10", "1000", "100000", "0", "1"}));
    EXPECT_FALSE(named({"-calib"}));
    EXPECT_FALSE(named({"-h"}));
    EXPECT_FALSE(named({"-c", "1"})) << "a short option is the old form: the usage or an error as before";
    EXPECT_TRUE(named({"--json"}));
    EXPECT_TRUE(named({"--start-freq", "1k", "--stop-freq", "1M"}));
    EXPECT_TRUE(named({"1", "1", "--help"}));
}

TEST(BodeSpec, FrequenciesAsTheOldTool) {
    for (const auto& [start, stop, steps] : std::vector<std::tuple<double, double, unsigned>>{{100, 62.5e6, 500}, {1000, 100000, 10}, {3, 3e6, 7}, {1e3, 1e3, 2}}) {
        for (const unsigned log : {0u, 1u}) {
            const auto want = oldFrequencies(start, stop, steps, log);
            const auto got = bodetool::sweepFrequencies(start, stop, steps, log != 0);
            ASSERT_EQ(got.size(), want.size());
            for (size_t i = 0; i < got.size(); ++i) {
                EXPECT_EQ(got[i], want[i]) << start << ".." << stop << " step " << i << (log ? " log" : " lin");
            }
        }
    }
    const auto f = bodetool::sweepFrequencies(1000, 100000, 10, false);
    EXPECT_FLOAT_EQ(f[1], 12000) << "the example of the documentation";
}

TEST(BodeBody, SweepJson) {
    FakeBodeHw hw;
    hw.hasCalibration = true;
    const auto r = runBode(hw, {"--start-freq", "1k", "--stop-freq", "100k", "--steps", "3", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    const auto pts = pointsOf(r.out);
    ASSERT_EQ(occurrences(pts, "\"frequency_hz\""), 3u) << r.out;
    EXPECT_NEAR(number(pts, "frequency_hz", 1), 10e3, 1e-2);
    // -3.01 dB and -45 deg at 10 kHz, minus the calibration (+1 dB, +2 deg)
    EXPECT_NEAR(number(pts, "gain_db", 1), -3.0103 - 1, 1e-3);
    EXPECT_NEAR(number(pts, "phase_deg", 1), -45 - 2, 1e-3);
    EXPECT_EQ(text(r.out, "calibration"), "used");
    EXPECT_EQ(text(r.out, "scale"), "log");
    EXPECT_EQ(number(r.out, "periods"), 8);
    EXPECT_EQ(number(r.out, "amplitude_v"), 0.5);
    // the order: the image and locks, the calibration, librp, the points, the output off, librp released last
    EXPECT_LT(hw.index("readCalibration()"), hw.index("init()"));
    EXPECT_EQ(hw.count("measure("), 3u);
    EXPECT_EQ(hw.calls[hw.index("init()") + 1], "measure(0.5, 0, 8, 1000, 1)");
    EXPECT_EQ(hw.calls.back(), "release()");
    EXPECT_GE(hw.count("outputOff()"), 1u);
    EXPECT_LT(hw.index("outputOff()"), hw.index("release()"));
    // the locks are free again
    EXPECT_NO_THROW(board::SubsystemLock::take("fast_dac", "test", hw.root()));
    EXPECT_NO_THROW(board::SubsystemLock::take("fast_adc", "test", hw.root()));
}

TEST(BodeBody, TextAsTheOldTable) {
    FakeBodeHw hw;
    const auto r = runBode(hw, {"--start-freq", "1000", "--stop-freq", "100000", "--steps", "10", "--scale", "lin", "--no-calibration"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    std::istringstream in(r.out);
    std::string line;
    std::getline(in, line);
    EXPECT_EQ(line, "Frequency [Hz]         Amplitude [dB]        Phase [deg]");
    std::getline(in, line);
    EXPECT_EQ(line, "1000.00    -0.0432137363    -5.7105932236") << "%.2f    %.10f    %.10f";
    int rows = 1;
    while (std::getline(in, line)) {
        ++rows;
    }
    EXPECT_EQ(rows, 10);
    EXPECT_EQ(hw.index("readCalibration()"), -1) << "--no-calibration";
}

TEST(BodeBody, AveragingAndInvalidPoints) {
    FakeBodeHw hw;
    hw.noise = 0.3f;  // +0.3 dB on every other measurement
    hw.invalid = {10000};
    const auto r = runBode(hw, {"--start-freq", "1k", "--stop-freq", "100k", "--steps", "3", "--averaging", "2", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    const auto pts = pointsOf(r.out);
    EXPECT_EQ(hw.count("measure("), 6u);
    ASSERT_EQ(occurrences(pts, "\"frequency_hz\""), 2u) << "10 kHz gave no number";
    EXPECT_EQ(number(r.out, "skipped_points"), 1);
    EXPECT_NEAR(number(pts, "gain_db"), -0.0432137 + 0.15, 1e-4) << "the mean of the two";
    EXPECT_EQ(text(r.out, "calibration"), "missing");
    EXPECT_NE(r.out.find("gave a number"), std::string::npos) << "a warning";
}

TEST(BodeBody, Calibrate) {
    FakeBodeHw hw;
    hw.hasCalibration = true;
    auto r = runBode(hw, {"--start-freq", "1k", "--stop-freq", "100k", "--steps", "3", "--calibrate", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(hw.index("readCalibration()"), -1) << "the raw response";
    ASSERT_EQ(hw.written.size(), 3u);
    EXPECT_NEAR(hw.written[1].gain, -3.0103, 1e-3);
    EXPECT_GT(hw.index("resetCalibration()"), hw.index("measure(0.5, 0, 8, 100000, 1)")) << "replaced after the whole sweep";
    EXPECT_EQ(text(r.out, "calibration"), "written");
    // stopped in the middle: the old calibration stays
    FakeBodeHw hw2;
    hw2.onMeasure = [](int n) {
        if (n == 2) {
            rp::cli::detail::noteSignal(SIGINT);
        }
    };
    r = runBode(hw2, {"--start-freq", "1k", "--stop-freq", "100k", "--steps", "3", "--calibrate", "--json"});
    EXPECT_EQ(r.exitCode, 130) << r.out;
    EXPECT_EQ(hw2.index("resetCalibration()"), -1);
    EXPECT_TRUE(hw2.written.empty());
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k", "--calibrate", "--no-calibration"}).exitCode, 2) << "conflict";
}

TEST(BodeBody, SignalStopsWithTheOutputOff) {
    FakeBodeHw hw;
    hw.onMeasure = [](int n) {
        if (n == 2) {
            rp::cli::detail::noteSignal(SIGTERM);
        }
    };
    const auto r = runBode(hw, {"--start-freq", "1k", "--stop-freq", "100k", "--steps", "50", "--json"});
    EXPECT_EQ(r.exitCode, 130) << r.out;
    EXPECT_NE(r.out.find("E_INTERRUPTED"), std::string::npos);
    EXPECT_EQ(hw.count("measure("), 2u) << "stopped before the next measurement";
    EXPECT_GE(hw.index("outputOff()"), 0);
    EXPECT_EQ(hw.calls.back(), "release()");
}

TEST(BodeBody, Checks) {
    FakeBodeHw hw;
    EXPECT_EQ(runBode(hw, {"--start-freq", "10k", "--stop-freq", "1k"}).exitCode, 3) << "stop below start";
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "70M"}).exitCode, 3) << "above half the ADC rate";
    EXPECT_EQ(runBode(hw, {"--start-freq", "0.5", "--stop-freq", "1k"}).exitCode, 3);
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k", "--amplitude", "0.8", "--offset", "0.5"}).exitCode, 3) << "beyond the output";
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k", "--amplitude", "0"}).exitCode, 3);
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k"}).exitCode, 2) << "--stop-freq is needed";
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k", "--steps", "1"}).exitCode, 3);
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k"}, facts4in()).exitCode, 7) << "no outputs";
    EXPECT_EQ(runBode(hw, {"--start-freq", "100k", "--stop-freq", "2M"}, facts122()).exitCode, 3) << "below 300 kHz on the 122-16";
    EXPECT_EQ(hw.count("measure("), 0u) << "nothing measured";
    hw.initCode = 1;
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k", "--json"}).exitCode, 6) << "rp_Init failed";
    EXPECT_EQ(hw.calls.back(), "release()");
}

TEST(BodeBody, Busy) {
    FakeBodeHw hw;
    hw.write("tmp/loaded_fpga.inf", "logic");
    auto r = runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_EQ(hw.index("init()"), -1);
    hw.write("tmp/loaded_fpga.inf", "v0.94");
    {
        const auto held = board::SubsystemLock::take("fast_adc", "rp-acquire", hw.root());
        r = runBode(hw, {"--start-freq", "1k", "--stop-freq", "2k", "--json"});
        EXPECT_EQ(r.exitCode, 4) << r.out;
        EXPECT_NE(r.out.find("rp-acquire"), std::string::npos) << "names the holder";
    }
    EXPECT_EQ(hw.index("init()"), -1);
}

TEST(BodeBody, OutCsv) {
    FakeBodeHw hw;
    const auto path = (std::filesystem::path(hw.root()) / "bode.csv").string();
    const auto r = runBode(hw, {"--start-freq", "1k", "--stop-freq", "100k", "--steps", "3", "--out", path, "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    std::ifstream in(path);
    std::string head;
    std::getline(in, head);
    EXPECT_EQ(head, "frequency_hz,gain_db,phase_deg");
    int rows = 0;
    for (std::string line; std::getline(in, line);) {
        ++rows;
    }
    EXPECT_EQ(rows, 3);
    EXPECT_EQ(text(r.out, "format"), "csv");
    // an existing file without --force: nothing measured
    hw.calls.clear();
    EXPECT_EQ(runBode(hw, {"--start-freq", "1k", "--stop-freq", "100k", "--out", path}).exitCode, 2);
    EXPECT_EQ(hw.count("measure("), 0u);
}

TEST(BodeBody, Examples) {
    FakeBodeHw hw;
    const auto ctx = board::Context::fromFacts(facts125());
    const auto b = bodetool::makeBode(ctx);
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(b.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return bodetool::run(b, ctx, v, out, hw); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 2u);
}
