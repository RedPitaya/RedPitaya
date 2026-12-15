/**
 * VIGO NDIR demo: signal processing of the detector channels.
 *
 * No Red Pitaya API here: the back end hands in one buffer per modulation
 * period (in volts, starting at the trigger edge) and gets back the amplitude,
 * the relative absorption and the channel state. Host unit tests live in
 * ../tests.
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace ndir {

constexpr int CHANNELS = 2;  // IN1 = CO2, IN2 = butane

/* Amplitude of one period of one channel. */
struct PeriodAmplitude {
    bool valid = false;      // false: buffer shorter than one period or bad rates
    double amplitude = 0;    // fundamental at f_mod, peak value, V (lock-in)
    double phase = 0;        // phase of the fundamental against the buffer start, rad
    double vpp = 0;          // max - min of the smoothed period, V
    double offset = 0;       // mean level, V
    double peak_abs = 0;     // largest |sample| of the raw period, V
};

/*
 * Lock-in amplitude of the fundamental over exactly one period.
 *
 * Synchronous demodulation (cos / sin sums) over the samples of one period.
 * Works for any periodic shape (square, exponential rise and fall of a
 * thermal emitter): only the fundamental is taken, and the magnitude does not
 * depend on the phase lag of the emitter and detector. A linear baseline
 * drift is removed first; its slope comes from the samples after the period
 * (count > n): x[n + i] - x[i] is pure drift for a periodic signal. With
 * count == n no drift correction is made.
 *
 * samples: count values in V, the first one at the trigger edge.
 * fs: sample rate, Hz. fmod: modulation frequency, Hz.
 * Uses round(fs / fmod) samples; needs count >= that.
 */
PeriodAmplitude measurePeriod(const float *samples, std::size_t count, double fs, double fmod);

/* Samples in one period, or 0 if the rates are not usable. */
std::size_t samplesPerPeriod(double fs, double fmod);

/*
 * Decimation for the acquisition: the ring buffer (buffer_size samples) must
 * hold at least margin periods, so one period plus the drift tail can be read
 * after the next trigger while the ADC keeps writing (arm keep).
 * Result in 16..65536 (the RP decimation range); 0 if rate or fmod are unusable.
 */
uint32_t chooseDecimation(double adc_rate, double fmod, std::size_t buffer_size, double margin = 2.5);

/*
 * Distance between two trigger write pointers, in periods of n samples:
 * 1 = the next period, k > 1 = k - 1 triggers missed, 0 = not a whole number of
 * periods (spurious edge or a restart: resynchronise). tolerance is a fraction of n.
 */
int triggerPeriods(std::size_t distance, std::size_t n, double tolerance = 0.02);

/* User settings (SETTINGS menu, D15), stored next to the calibration. */
struct Settings {
    std::array<int, CHANNELS> gain{20, 20};  // 1 (LV) or 20 (HV)
    int fmod = 1;                            // Hz, 1 or 2
};

bool validSettings(const Settings &s);
/* Text file "key=value", written to path.tmp and renamed. */
bool saveSettings(const std::string &path, const Settings &s);
/* Missing, broken or invalid file: false, *s keeps the defaults. */
bool loadSettings(const std::string &path, Settings *s);

enum class State {
    STOPPED,         // modulation off
    WARMING_UP,      // first periods after RUN, emitter not settled
    NOT_CALIBRATED,  // running, no valid A0 for the current settings
    CALIBRATING,     // collecting periods for A0
    MEASURING,       // percent value valid
    NO_SIGNAL,       // amplitude below the no signal threshold
    CLIPPED,         // input near the full scale of the selected gain
    BAD_INPUT,       // buffer shorter than one period, wrong rates
    NO_TRIGGER       // set by the back end: no modulation edge on the trigger input
};

const char *stateName(State state);

enum class CalResult {
    NONE,        // no calibration finished yet in this run
    OK,
    NO_SIGNAL,   // a period had no signal
    CLIPPED,     // a period was clipped
    UNSTABLE,    // the amplitude changed too much between the periods
    ABORTED      // stopped or settings changed during the calibration
};

const char *calResultName(CalResult result);

struct Config {
    double fmod = 1.0;               // Hz, 1 or 2
    std::array<double, CHANNELS> full_scale{20.0, 20.0};  // V: 1 for 1:1 (LV), 20 for 1:20 (HV)
    std::array<int, CHANNELS> gain{20, 20};                // 1 or 20, stored with A0
    int warmup_periods = 4;          // skipped after RUN (thermal emitter settles)
    int cal_periods = 4;             // periods averaged for A0
    double no_signal_v = 0.005;      // amplitude below this: NO SIGNAL
    double clip_fraction = 0.98;     // |sample| >= this x full scale: CLIPPED
    double cal_max_spread = 0.2;     // (max - min) / mean of the A0 periods above this: UNSTABLE
};

/* Baseline of one channel and the settings it was taken with. */
struct Baseline {
    bool valid = false;
    double a0 = 0;       // V
    double fmod = 0;     // Hz
    int gain = 0;        // 1 or 20
    int64_t time = 0;    // unix time of the calibration
};

/* Calibration data of both channels, as stored on the SD card. */
struct Calibration {
    std::array<Baseline, CHANNELS> ch;
};

/* Text file "key=value", written to path.tmp and renamed. */
bool saveCalibration(const std::string &path, const Calibration &cal);
/* Missing or broken file: returns false and leaves every channel invalid. */
bool loadCalibration(const std::string &path, Calibration *cal);

struct ChannelResult {
    State state = State::STOPPED;
    PeriodAmplitude period;
    double percent = 0;    // relative absorption 0..100, valid only in MEASURING
    bool has_percent = false;
    double a0 = 0;         // baseline in use, V (0 if none)
};

struct Result {
    std::array<ChannelResult, CHANNELS> ch;
    uint64_t periods = 0;          // periods processed since start()
    int cal_done = 0;              // periods collected in the running calibration
    int cal_total = 0;             // cal_periods while calibrating, else 0
    int warmup_left = 0;
};

/* Relative absorption (1 - a / a0) x 100 %, clamped to 0..100. */
double relativeAbsorption(double a, double a0);

/*
 * Per period processing of both channels: warm-up, calibration, percent.
 * Not thread safe: one owner (the acquisition thread) calls it.
 */
class Processor {
public:
    explicit Processor(const Config &cfg = Config());

    /* New settings. Baselines taken with another f_mod or gain become unusable. */
    void setConfig(const Config &cfg);
    const Config &config() const { return m_cfg; }

    /* Baselines loaded from the file; kept only where they match the settings. */
    void setCalibration(const Calibration &cal);
    const Calibration &calibration() const { return m_cal; }
    bool isCalibrated(int ch) const;

    /* RUN: warm-up starts again. STOP: aborts a running calibration. */
    void start();
    void stop();
    bool running() const { return m_running; }

    /*
     * CALIBRATE: collect the next cal_periods periods (after the warm-up) for A0.
     * Returns false when stopped.
     */
    bool requestCalibration();
    bool calibrating() const { return m_cal_pending; }
    /* Aborts a running calibration (result ABORTED); e.g. when the trigger is lost. */
    void abortCalibration();

    /* Outcome of the last finished calibration, per channel. */
    CalResult lastCalResult(int ch) const { return m_cal_result[ch]; }
    /* True once after a calibration changed a baseline: save the file. */
    bool takeCalibrationChanged();

    /* Unix time stored with a new baseline; the back end sets it before process(). */
    void setTime(int64_t now) { m_now = now; }

    /* One period of both channels; buffers in V from the trigger edge. */
    Result process(const float *ch1, const float *ch2, std::size_t count, double fs);

    const Result &last() const { return m_last; }

private:
    void finishCalibration();
    bool baselineUsable(int ch) const;

    Config m_cfg;
    Calibration m_cal;
    bool m_running = false;
    int m_warmup_left = 0;
    uint64_t m_periods = 0;

    bool m_cal_pending = false;
    int m_cal_done = 0;
    std::array<double, CHANNELS> m_cal_sum{};
    std::array<double, CHANNELS> m_cal_min{};
    std::array<double, CHANNELS> m_cal_max{};
    std::array<CalResult, CHANNELS> m_cal_fail{};  // first failure in the running calibration
    std::array<CalResult, CHANNELS> m_cal_result{};
    bool m_cal_changed = false;
    int64_t m_now = 0;

    Result m_last;
};

}  // namespace ndir
