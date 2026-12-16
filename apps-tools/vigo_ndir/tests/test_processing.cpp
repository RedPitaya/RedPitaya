/*
 * Host tests of the VIGO NDIR processing on synthetic detector signals:
 * sine, square and thermal emitter shapes; noise, drift, offset, phase lag;
 * no signal, clipping, short buffers; 1 and 2 Hz at the ADC rates of all
 * supported boards; the warm-up / calibration / measuring flow; the A0 file.
 */

#include "ndir_processing.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <locale>
#include <random>
#include <string>
#include <vector>

#include <unistd.h>

using namespace ndir;

namespace {

constexpr std::size_t BUFFER = 16384;  // RP ADC buffer, samples

enum class Shape { SINE, SQUARE, THERMAL };

/* Detector signal at the RP input, as seen from the trigger edge. */
struct Signal {
    double fs = 125e6 / 8192;
    double fmod = 1.0;
    Shape shape = Shape::THERMAL;
    double amp = 0.1;       // SINE: peak; SQUARE / THERMAL: drive step height, V
    double tau = 0.08;      // THERMAL: emitter + detector time constant, s
    double offset = 0.0;    // V
    double noise = 0.0;     // white noise rms, V
    double drift = 0.0;     // baseline slope, V/s
    double lag = 0.0;       // delay of the response after the trigger, s
    double clip = 1e9;      // input saturates at +-clip, V
    uint32_t seed = 1;
};

std::vector<float> generate(const Signal &s, std::size_t count = BUFFER) {
    std::vector<float> out(count);
    std::mt19937 rng(s.seed);
    std::normal_distribution<double> gauss(0.0, 1.0);
    const double period = 1.0 / s.fmod;

    auto drive = [&](double t) {
        double ph = std::fmod(t - s.lag, period);
        if (ph < 0) ph += period;
        return ph < period / 2 ? 1.0 : 0.0;
    };

    // First order response: run ten periods before the buffer so it is settled.
    const double alpha = 1.0 - std::exp(-1.0 / (s.fs * s.tau));
    double y = 0;
    if (s.shape == Shape::THERMAL) {
        const long pre = long(10 * period * s.fs);
        for (long i = -pre; i < 0; i++) {
            y += alpha * (drive(double(i) / s.fs) - y);
        }
    }
    for (std::size_t i = 0; i < count; i++) {
        const double t = double(i) / s.fs;
        double v = 0;
        switch (s.shape) {
            case Shape::SINE: v = s.amp * std::cos(2 * M_PI * s.fmod * (t - s.lag)); break;
            case Shape::SQUARE: v = s.amp * (drive(t) - 0.5); break;
            case Shape::THERMAL:
                y += alpha * (drive(t) - y);
                v = s.amp * (y - 0.5);
                break;
        }
        v += s.offset + s.drift * t + s.noise * gauss(rng);
        out[i] = float(std::clamp(v, -s.clip, s.clip));
    }
    return out;
}

double amplitudeOf(const Signal &s) {
    auto buf = generate(s);
    auto p = measurePeriod(buf.data(), buf.size(), s.fs, s.fmod);
    EXPECT_TRUE(p.valid);
    return p.amplitude;
}

struct Board {
    const char *name;
    double rate;  // fast_adc_rate of the hardware profile
};

/* SDRlab 122-16 is not supported (D17). */
const Board BOARDS[] = {
    {"125-14 / 125-10 / 125-14 4-input", 125e6},
    {"250-12", 250e6},
    {"65-16", 62.5e6},
};

double sampleRate(const Board &b, double fmod) {
    return b.rate / double(chooseDecimation(b.rate, fmod, BUFFER));
}

/* Feeds one period of both channels into the processor. */
Result feed(Processor &p, Signal s1, Signal s2, uint32_t seed) {
    s1.seed = seed * 2 + 1;
    s2.seed = seed * 2 + 2;
    auto b1 = generate(s1);
    auto b2 = generate(s2);
    return p.process(b1.data(), b2.data(), b1.size(), s1.fs);
}

std::string tempPath(const char *name) {
    return std::string(::testing::TempDir()) + "ndir_" + name + "_" + std::to_string(::getpid());
}

}  // namespace

/* ---------- amplitude of one period ---------- */

TEST(Measure, SineAmplitudeAnyPhase) {
    for (double lag : {0.0, 0.1, 0.37, 0.8}) {
        Signal s;
        s.shape = Shape::SINE;
        s.amp = 0.25;
        s.lag = lag;
        auto buf = generate(s);
        auto p = measurePeriod(buf.data(), buf.size(), s.fs, s.fmod);
        ASSERT_TRUE(p.valid);
        EXPECT_NEAR(p.amplitude, 0.25, 0.25 * 1e-3) << "lag " << lag;
        EXPECT_NEAR(p.vpp, 0.5, 0.5 * 0.01) << "lag " << lag;
    }
}

TEST(Measure, SquareFundamental) {
    Signal s;
    s.shape = Shape::SQUARE;
    s.amp = 1.0;  // +-0.5 V square: fundamental 4 / pi x 0.5
    EXPECT_NEAR(amplitudeOf(s), 2.0 / M_PI, 2.0 / M_PI * 2e-3);
}

TEST(Measure, ThermalShapeRatioIsExact) {
    // The percent value only needs amplitudes proportional to the optical
    // signal, whatever the waveform.
    Signal s;
    const double a0 = amplitudeOf(s);
    s.amp *= 0.7;
    EXPECT_NEAR(amplitudeOf(s) / a0, 0.7, 1e-4);
}

TEST(Measure, PhaseLagDoesNotChangeAmplitude) {
    Signal s;
    const double ref = amplitudeOf(s);
    for (double lag : {0.05, 0.2, 0.5, 0.9}) {
        s.lag = lag;
        EXPECT_NEAR(amplitudeOf(s), ref, ref * 1e-3) << "lag " << lag;
    }
}

TEST(Measure, OffsetIsIgnored) {
    Signal s;
    const double ref = amplitudeOf(s);
    s.offset = 2.5;
    auto buf = generate(s);
    auto p = measurePeriod(buf.data(), buf.size(), s.fs, s.fmod);
    EXPECT_NEAR(p.amplitude, ref, ref * 1e-4);
    EXPECT_NEAR(p.offset, 2.5, 1e-3);
    EXPECT_NEAR(p.peak_abs, 2.5 + s.amp / 2, 0.01);
}

TEST(Measure, LinearDriftIsRemoved) {
    Signal s;
    const double ref = amplitudeOf(s);
    s.drift = 0.05;  // 50 mV per second, as large as the signal
    EXPECT_NEAR(amplitudeOf(s), ref, ref * 2e-3);
}

TEST(Measure, NoiseDoesNotBiasAmplitude) {
    // max - min of raw samples grows with noise; the lock-in does not.
    Signal s;
    s.amp = 0.05;
    const double ref = amplitudeOf(s);
    s.noise = 0.02;
    double sum = 0, sum2 = 0;
    const int n = 50;
    for (int i = 0; i < n; i++) {
        s.seed = 100 + i;
        double a = amplitudeOf(s);
        sum += a;
        sum2 += a * a;
    }
    const double mean = sum / n;
    const double sd = std::sqrt(std::max(0.0, sum2 / n - mean * mean));
    EXPECT_NEAR(mean, ref, ref * 0.01);
    // Lock-in alone: sd = noise x sqrt(2 / n). The drift estimate from the
    // samples after the period adds less than that again.
    const double lockin_sd = s.noise * std::sqrt(2.0 / double(samplesPerPeriod(s.fs, s.fmod)));
    EXPECT_LT(sd, 2.0 * lockin_sd);
}

TEST(Measure, AllBoardsBothFrequencies) {
    for (const Board &b : BOARDS) {
        for (double fmod : {1.0, 2.0}) {
            Signal s;
            s.fs = sampleRate(b, fmod);
            s.fmod = fmod;
            s.noise = 0.002;
            const std::size_t n = samplesPerPeriod(s.fs, fmod);
            ASSERT_GT(n, 0u) << b.name;
            ASSERT_LE(n, BUFFER) << b.name << " " << fmod << " Hz: period does not fit the buffer";
            const double a0 = amplitudeOf(s);
            s.amp *= 0.6;
            s.seed++;
            EXPECT_NEAR(relativeAbsorption(amplitudeOf(s), a0), 40.0, 0.5) << b.name << " " << fmod << " Hz";
        }
    }
}

TEST(Acquisition, DecimationLeavesRoomForReading) {
    for (const Board &b : BOARDS) {
        for (double fmod : {1.0, 2.0}) {
            const uint32_t dec = chooseDecimation(b.rate, fmod, BUFFER);
            ASSERT_GE(dec, 16u) << b.name;
            ASSERT_LE(dec, 65536u) << b.name;
            const std::size_t n = samplesPerPeriod(b.rate / dec, fmod);
            // One period plus the drift tail must be readable after the next
            // trigger, with at least half a period before the ADC overwrites it.
            EXPECT_GE(double(BUFFER), 2.4 * double(n)) << b.name << " " << fmod << " Hz";
            EXPECT_LE(double(BUFFER), 2.6 * double(n)) << b.name << " " << fmod << " Hz";
            EXPECT_GT(n, 6000u) << b.name;  // plenty of samples for a 1-2 Hz lock-in
        }
    }
    EXPECT_EQ(chooseDecimation(125e6, 0.0001, BUFFER), 65536u);  // clamped
    EXPECT_EQ(chooseDecimation(125e6, 1e6, BUFFER), 16u);
    EXPECT_EQ(chooseDecimation(0, 1, BUFFER), 0u);
    EXPECT_EQ(chooseDecimation(125e6, 1, 0), 0u);
}

TEST(Acquisition, TriggerSpacing) {
    const std::size_t n = 6302;  // 65-16 on the bench: 62.5 MHz / 9918 at 1 Hz
    EXPECT_EQ(triggerPeriods(6301, n), 1);
    EXPECT_EQ(triggerPeriods(6302, n), 1);
    EXPECT_EQ(triggerPeriods(2 * n + 3, n), 2);   // one trigger missed
    EXPECT_EQ(triggerPeriods(3 * n - 5, n), 3);
    EXPECT_EQ(triggerPeriods(n / 2, n), 0);       // spurious edge
    EXPECT_EQ(triggerPeriods(n + n / 10, n), 0);
    EXPECT_EQ(triggerPeriods(0, n), 0);
    EXPECT_EQ(triggerPeriods(100, 0), 0);
}

TEST(Measure, ShortBufferOrBadRate) {
    Signal s;
    auto buf = generate(s);
    const std::size_t n = samplesPerPeriod(s.fs, s.fmod);
    EXPECT_FALSE(measurePeriod(buf.data(), n - 1, s.fs, s.fmod).valid);
    EXPECT_TRUE(measurePeriod(buf.data(), n, s.fs, s.fmod).valid);
    EXPECT_FALSE(measurePeriod(buf.data(), buf.size(), 0, 1).valid);
    EXPECT_FALSE(measurePeriod(buf.data(), buf.size(), s.fs, 0).valid);
    EXPECT_FALSE(measurePeriod(buf.data(), buf.size(), NAN, 1).valid);
    EXPECT_FALSE(measurePeriod(nullptr, buf.size(), s.fs, s.fmod).valid);
}

TEST(Measure, SpeedOfOnePeriod) {
    Signal s;
    auto buf = generate(s);
    const auto t0 = std::chrono::steady_clock::now();
    const int n = 20;
    for (int i = 0; i < n; i++) {
        measurePeriod(buf.data(), buf.size(), s.fs, s.fmod);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
    std::printf("[          ] measurePeriod, %zu samples: %.2f ms on the host\n", samplesPerPeriod(s.fs, s.fmod), ms);
}

/* ---------- percent ---------- */

TEST(Percent, FormulaAndClamp) {
    EXPECT_DOUBLE_EQ(relativeAbsorption(0.08, 0.1), 20.0);
    EXPECT_DOUBLE_EQ(relativeAbsorption(0.1, 0.1), 0.0);
    EXPECT_DOUBLE_EQ(relativeAbsorption(0.12, 0.1), 0.0);   // more light than the baseline
    EXPECT_DOUBLE_EQ(relativeAbsorption(0.0, 0.1), 100.0);
    EXPECT_DOUBLE_EQ(relativeAbsorption(-1.0, 0.1), 100.0);
    EXPECT_DOUBLE_EQ(relativeAbsorption(0.05, 0.0), 0.0);   // no baseline: guarded
    EXPECT_DOUBLE_EQ(relativeAbsorption(0.05, -1.0), 0.0);
    EXPECT_DOUBLE_EQ(relativeAbsorption(NAN, 0.1), 0.0);
}

/* ---------- processor flow ---------- */

class Flow : public ::testing::Test {
protected:
    Config cfg;
    Signal co2, butane;
    uint32_t seed = 1;

    void SetUp() override {
        co2.amp = 0.2;
        co2.noise = 0.001;
        butane.amp = 0.1;
        butane.noise = 0.001;
    }
    Result step(Processor &p) { return feed(p, co2, butane, seed++); }
    void warmUp(Processor &p) {
        for (int i = 0; i < cfg.warmup_periods; i++) {
            step(p);
        }
    }
    void calibrate(Processor &p) {
        ASSERT_TRUE(p.requestCalibration());
        for (int i = 0; i < cfg.cal_periods; i++) {
            step(p);
        }
        ASSERT_FALSE(p.calibrating());
    }
};

TEST_F(Flow, StoppedUntilStart) {
    Processor p(cfg);
    auto r = step(p);
    EXPECT_EQ(r.ch[0].state, State::STOPPED);
    EXPECT_FALSE(r.ch[0].has_percent);
    EXPECT_TRUE(r.ch[0].period.valid);  // the amplitude is still measured
    EXPECT_FALSE(p.requestCalibration());
}

TEST_F(Flow, WarmUpThenNotCalibrated) {
    Processor p(cfg);
    p.start();
    for (int i = 0; i < cfg.warmup_periods; i++) {
        auto r = step(p);
        EXPECT_EQ(r.ch[0].state, State::WARMING_UP);
        EXPECT_EQ(r.warmup_left, cfg.warmup_periods - 1 - i);
    }
    auto r = step(p);
    EXPECT_EQ(r.ch[0].state, State::NOT_CALIBRATED);
    EXPECT_EQ(r.ch[1].state, State::NOT_CALIBRATED);
    EXPECT_FALSE(r.ch[0].has_percent);
}

TEST_F(Flow, CalibrateThenMeasure) {
    Processor p(cfg);
    p.setTime(1700000000);
    p.start();
    warmUp(p);
    ASSERT_TRUE(p.requestCalibration());
    for (int i = 0; i < cfg.cal_periods; i++) {
        auto r = step(p);
        EXPECT_EQ(r.ch[0].state, State::CALIBRATING);
        EXPECT_FALSE(r.ch[0].has_percent);  // readings blanked
        EXPECT_EQ(r.cal_done, i + 1);
        EXPECT_EQ(r.cal_total, cfg.cal_periods);
    }
    EXPECT_FALSE(p.calibrating());
    EXPECT_EQ(p.lastCalResult(0), CalResult::OK);
    EXPECT_EQ(p.lastCalResult(1), CalResult::OK);
    EXPECT_TRUE(p.takeCalibrationChanged());
    EXPECT_FALSE(p.takeCalibrationChanged());
    EXPECT_EQ(p.calibration().ch[0].time, 1700000000);
    EXPECT_EQ(p.calibration().ch[0].gain, 20);
    EXPECT_DOUBLE_EQ(p.calibration().ch[0].fmod, 1.0);

    auto r = step(p);
    ASSERT_EQ(r.ch[0].state, State::MEASURING);
    EXPECT_EQ(r.cal_done, 0);
    EXPECT_EQ(r.cal_total, 0);
    EXPECT_NEAR(r.ch[0].percent, 0.0, 0.5);
    EXPECT_NEAR(r.ch[1].percent, 0.0, 0.5);
    EXPECT_GT(r.ch[0].a0, 0.0);

    co2.amp *= 0.75;    // 25 % absorption on CO2
    butane.amp *= 0.9;  // 10 % on butane
    r = step(p);
    EXPECT_NEAR(r.ch[0].percent, 25.0, 0.5);
    EXPECT_NEAR(r.ch[1].percent, 10.0, 0.5);
}

TEST_F(Flow, CalibrationWaitsForWarmUp) {
    Processor p(cfg);
    p.start();
    ASSERT_TRUE(p.requestCalibration());
    for (int i = 0; i < cfg.warmup_periods; i++) {
        auto r = step(p);
        EXPECT_EQ(r.ch[0].state, State::WARMING_UP);
        EXPECT_EQ(r.cal_done, 0);
    }
    for (int i = 0; i < cfg.cal_periods; i++) {
        EXPECT_EQ(step(p).ch[0].state, State::CALIBRATING);
    }
    EXPECT_EQ(p.lastCalResult(0), CalResult::OK);
    EXPECT_EQ(step(p).ch[0].state, State::MEASURING);
}

TEST_F(Flow, NoSignalChannelFailsAlone) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    butane.amp = 0;  // detector unplugged: noise only
    calibrate(p);
    EXPECT_EQ(p.lastCalResult(0), CalResult::OK);
    EXPECT_EQ(p.lastCalResult(1), CalResult::NO_SIGNAL);
    auto r = step(p);
    EXPECT_EQ(r.ch[0].state, State::MEASURING);
    EXPECT_EQ(r.ch[1].state, State::NO_SIGNAL);
    EXPECT_FALSE(p.isCalibrated(1));
}

TEST_F(Flow, NoSignalWhileMeasuring) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    calibrate(p);
    co2.amp = 0.002;
    auto r = step(p);
    EXPECT_EQ(r.ch[0].state, State::NO_SIGNAL);
    EXPECT_FALSE(r.ch[0].has_percent);
    EXPECT_EQ(r.ch[1].state, State::MEASURING);
}

TEST_F(Flow, ClippedOnLowGain) {
    cfg.full_scale = {1.0, 20.0};
    cfg.gain = {1, 20};
    Processor p(cfg);
    p.start();
    warmUp(p);
    co2.amp = 2.4;      // +-1.2 V into the +-1 V range
    co2.clip = 1.0;
    calibrate(p);
    EXPECT_EQ(p.lastCalResult(0), CalResult::CLIPPED);
    EXPECT_EQ(p.lastCalResult(1), CalResult::OK);
    EXPECT_EQ(step(p).ch[0].state, State::CLIPPED);

    co2.amp = 1.2;  // +-0.6 V fits
    co2.clip = 1e9;
    EXPECT_EQ(step(p).ch[0].state, State::NOT_CALIBRATED);
}

TEST_F(Flow, UnstableBaselineRejected) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    ASSERT_TRUE(p.requestCalibration());
    const double base = co2.amp;
    for (int i = 0; i < cfg.cal_periods; i++) {
        co2.amp = base * (1.0 - 0.1 * i);  // falls by 30 % during the calibration
        step(p);
    }
    EXPECT_EQ(p.lastCalResult(0), CalResult::UNSTABLE);
    EXPECT_EQ(p.lastCalResult(1), CalResult::OK);
    EXPECT_FALSE(p.isCalibrated(0));
}

TEST_F(Flow, StopAbortsCalibration) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    ASSERT_TRUE(p.requestCalibration());
    step(p);
    p.stop();
    EXPECT_FALSE(p.calibrating());
    EXPECT_EQ(p.lastCalResult(0), CalResult::ABORTED);
    EXPECT_FALSE(p.takeCalibrationChanged());
    EXPECT_EQ(step(p).ch[0].state, State::STOPPED);
}

TEST_F(Flow, AbortCalibrationFromOutside) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    ASSERT_TRUE(p.requestCalibration());
    step(p);
    p.abortCalibration();  // the back end lost the trigger
    EXPECT_FALSE(p.calibrating());
    EXPECT_EQ(p.lastCalResult(0), CalResult::ABORTED);
    EXPECT_EQ(step(p).ch[0].state, State::NOT_CALIBRATED);
    EXPECT_STREQ(stateName(State::NO_TRIGGER), "NO_TRIGGER");
}

TEST_F(Flow, RecalibrationReplacesBaseline) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    calibrate(p);
    const double first = p.calibration().ch[0].a0;
    p.takeCalibrationChanged();
    co2.amp *= 0.5;  // e.g. the emitter aged or the cell was refilled
    calibrate(p);
    EXPECT_TRUE(p.takeCalibrationChanged());
    EXPECT_NEAR(p.calibration().ch[0].a0 / first, 0.5, 0.01);
    EXPECT_NEAR(step(p).ch[0].percent, 0.0, 0.5);
}

TEST_F(Flow, FrequencyChangeNeedsOwnBaseline) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    calibrate(p);

    Config c2 = cfg;
    c2.fmod = 2.0;
    p.setConfig(c2);
    co2.fs = butane.fs = 125e6 / 4096;
    co2.fmod = butane.fmod = 2.0;
    EXPECT_EQ(step(p).ch[0].state, State::WARMING_UP);  // emitter timing changed
    warmUp(p);
    EXPECT_EQ(step(p).ch[0].state, State::NOT_CALIBRATED);
    EXPECT_FALSE(p.isCalibrated(0));

    // Back to 1 Hz: the 1 Hz baseline is still there.
    p.setConfig(cfg);
    co2.fs = butane.fs = 125e6 / 8192;
    co2.fmod = butane.fmod = 1.0;
    for (int i = 0; i < cfg.warmup_periods; i++) {
        step(p);
    }
    EXPECT_EQ(step(p).ch[0].state, State::MEASURING);
}

TEST_F(Flow, GainChangeNeedsOwnBaseline) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    calibrate(p);
    Config c2 = cfg;
    c2.gain = {1, 20};
    c2.full_scale = {1.0, 20.0};
    p.setConfig(c2);
    warmUp(p);
    auto r = step(p);
    EXPECT_EQ(r.ch[0].state, State::NOT_CALIBRATED);
    EXPECT_EQ(r.ch[1].state, State::MEASURING);
}

TEST_F(Flow, SettingsChangeAbortsCalibration) {
    Processor p(cfg);
    p.start();
    warmUp(p);
    ASSERT_TRUE(p.requestCalibration());
    step(p);
    Config c2 = cfg;
    c2.gain = {1, 1};
    c2.full_scale = {1.0, 1.0};
    p.setConfig(c2);
    EXPECT_FALSE(p.calibrating());
    EXPECT_EQ(p.lastCalResult(0), CalResult::ABORTED);
}

TEST_F(Flow, ShortBufferIsBadInput) {
    Processor p(cfg);
    p.start();
    auto b = generate(co2, 1000);
    auto r = p.process(b.data(), b.data(), b.size(), co2.fs);
    EXPECT_EQ(r.ch[0].state, State::BAD_INPUT);
}

TEST_F(Flow, CleanAirReadingIsSteady) {
    // Realistic noise: percent at clean air stays well under the 5 % highlight.
    co2.amp = 0.05;
    co2.noise = 0.01;
    Processor p(cfg);
    p.start();
    warmUp(p);
    calibrate(p);
    double worst = 0;
    for (int i = 0; i < 60; i++) {
        auto r = step(p);
        ASSERT_EQ(r.ch[0].state, State::MEASURING);
        worst = std::max(worst, r.ch[0].percent);
    }
    EXPECT_LT(worst, 5.0);
}

TEST_F(Flow, StoredBaselineUsedAfterRestart) {
    Calibration cal;
    cal.ch[0] = {true, 0.15, 1.0, 20, 1};
    cal.ch[1] = {true, 0.07, 2.0, 20, 1};  // taken at 2 Hz: not usable at 1 Hz
    Processor p(cfg);
    p.setCalibration(cal);
    EXPECT_TRUE(p.isCalibrated(0));
    EXPECT_FALSE(p.isCalibrated(1));
    p.start();
    warmUp(p);
    auto r = step(p);
    EXPECT_EQ(r.ch[0].state, State::MEASURING);
    EXPECT_DOUBLE_EQ(r.ch[0].a0, 0.15);
    EXPECT_EQ(r.ch[1].state, State::NOT_CALIBRATED);
}

/* ---------- calibration file ---------- */

TEST(CalFile, RoundTrip) {
    const std::string path = tempPath("roundtrip");
    Calibration c;
    c.ch[0] = {true, 0.123456789, 1.0, 20, 1765800000};
    c.ch[1] = {true, 0.0042, 2.0, 1, 1765800001};
    ASSERT_TRUE(saveCalibration(path, c));
    std::ifstream tmp(path + ".tmp");
    EXPECT_FALSE(tmp.good());  // renamed, nothing left behind

    Calibration r;
    ASSERT_TRUE(loadCalibration(path, &r));
    for (int ch = 0; ch < CHANNELS; ch++) {
        EXPECT_TRUE(r.ch[ch].valid);
        EXPECT_NEAR(r.ch[ch].a0, c.ch[ch].a0, 1e-9);
        EXPECT_DOUBLE_EQ(r.ch[ch].fmod, c.ch[ch].fmod);
        EXPECT_EQ(r.ch[ch].gain, c.ch[ch].gain);
        EXPECT_EQ(r.ch[ch].time, c.ch[ch].time);
    }
    std::remove(path.c_str());
}

TEST(CalFile, OneChannelMissing) {
    const std::string path = tempPath("onech");
    Calibration c;
    c.ch[1] = {true, 0.05, 1.0, 20, 5};
    ASSERT_TRUE(saveCalibration(path, c));
    Calibration r;
    ASSERT_TRUE(loadCalibration(path, &r));
    EXPECT_FALSE(r.ch[0].valid);
    EXPECT_TRUE(r.ch[1].valid);
    std::remove(path.c_str());
}

TEST(CalFile, MissingFile) {
    Calibration r;
    r.ch[0].valid = true;
    EXPECT_FALSE(loadCalibration(tempPath("does_not_exist"), &r));
    EXPECT_FALSE(r.ch[0].valid);
}

TEST(CalFile, BrokenContent) {
    const std::string path = tempPath("broken");
    const char *cases[] = {
        "version=1\nch1.valid=1\nch1.a0=abc\nch1.fmod=1\nch1.gain=20\n",  // bad number
        "version=2\nch1.valid=1\nch1.a0=0.1\nch1.fmod=1\nch1.gain=20\n",  // unknown version
        "ch1.valid=1\nch1.a0=0.1\nch1.fmod=1\nch1.gain=20\n",             // no version
        "version=1\ngarbage line\n",                                     // no key=value
    };
    for (const char *text : cases) {
        std::ofstream(path) << text;
        Calibration r;
        EXPECT_FALSE(loadCalibration(path, &r)) << text;
        EXPECT_FALSE(r.ch[0].valid) << text;
    }
    std::remove(path.c_str());
}

TEST(CalFile, InvalidValuesDropTheChannel) {
    const std::string path = tempPath("invalid");
    std::ofstream(path) << "version=1\n"
                           "ch1.valid=1\nch1.a0=0\nch1.fmod=1\nch1.gain=20\n"         // A0 = 0
                           "ch2.valid=1\nch2.a0=0.1\nch2.fmod=1\nch2.gain=5\n"        // no such gain
                           "future.key=1\n";                                          // ignored
    Calibration r;
    ASSERT_TRUE(loadCalibration(path, &r));
    EXPECT_FALSE(r.ch[0].valid);
    EXPECT_FALSE(r.ch[1].valid);
    std::remove(path.c_str());
}

TEST(CalFile, IndependentOfLocale) {
    std::locale comma;
    try {
        comma = std::locale("de_DE.UTF-8");
    } catch (const std::runtime_error &) {
        GTEST_SKIP() << "de_DE.UTF-8 not installed";
    }
    const std::locale saved = std::locale::global(comma);  // C and C++ global locale
    const std::string path = tempPath("locale");
    Calibration c;
    c.ch[0] = {true, 0.5, 1.0, 20, 1};
    ASSERT_TRUE(saveCalibration(path, c));
    std::ifstream in(path);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_NE(text.find("ch1.a0=0.5"), std::string::npos);
    Calibration r;
    EXPECT_TRUE(loadCalibration(path, &r));
    EXPECT_DOUBLE_EQ(r.ch[0].a0, 0.5);
    std::locale::global(saved);
    std::remove(path.c_str());
}

TEST(SettingsFile, RoundTripAndDefaults) {
    const std::string path = tempPath("settings");
    Settings s;
    s.gain = {1, 20};
    s.fmod = 2;
    ASSERT_TRUE(saveSettings(path, s));
    Settings r;
    ASSERT_TRUE(loadSettings(path, &r));
    EXPECT_EQ(r.gain[0], 1);
    EXPECT_EQ(r.gain[1], 20);
    EXPECT_EQ(r.fmod, 2);

    Settings d;
    EXPECT_FALSE(loadSettings(tempPath("no_settings"), &d));
    EXPECT_EQ(d.fmod, 1);
    EXPECT_EQ(d.gain[0], 20);
    std::remove(path.c_str());
}

TEST(SettingsFile, InvalidRejected) {
    const std::string path = tempPath("settings_bad");
    const char *cases[] = {
        "version=1\nfmod=3\nch1.gain=20\nch2.gain=20\n",
        "version=1\nfmod=1\nch1.gain=10\nch2.gain=20\n",
        "version=1\nfmod=x\n",
        "fmod=1\n",
    };
    for (const char *text : cases) {
        std::ofstream(path) << text;
        Settings r;
        r.fmod = 2;
        EXPECT_FALSE(loadSettings(path, &r)) << text;
        EXPECT_EQ(r.fmod, 2) << text;  // untouched
    }
    Settings bad;
    bad.fmod = 5;
    EXPECT_FALSE(saveSettings(path, bad));
    std::remove(path.c_str());
}

TEST(CalFile, UnwritableDirectory) {
    Calibration c;
    EXPECT_FALSE(saveCalibration("/nonexistent_dir_ndir/calib.conf", c));
}
