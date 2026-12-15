#include "ndir_processing.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <locale>
#include <sstream>
#include <fcntl.h>
#include <unistd.h>

namespace ndir {

namespace {

constexpr std::size_t MIN_PERIOD_SAMPLES = 16;
/* max - min of a moving average over window samples. */
double smoothedVpp(const float *x, std::size_t n, std::size_t window) {
    window = std::clamp<std::size_t>(window, 1, n);
    double sum = 0;
    for (std::size_t i = 0; i < window; i++) {
        sum += x[i];
    }
    double lo = sum, hi = sum;
    for (std::size_t i = window; i < n; i++) {
        sum += x[i] - x[i - window];
        lo = std::min(lo, sum);
        hi = std::max(hi, sum);
    }
    return (hi - lo) / double(window);
}

bool sameFmod(double a, double b) {
    return std::fabs(a - b) < 1e-6;
}

}  // namespace

std::size_t samplesPerPeriod(double fs, double fmod) {
    if (!std::isfinite(fs) || !std::isfinite(fmod) || fs <= 0 || fmod <= 0) {
        return 0;
    }
    double n = std::round(fs / fmod);
    if (n < double(MIN_PERIOD_SAMPLES) || n > 1e9) {
        return 0;
    }
    return std::size_t(n);
}

PeriodAmplitude measurePeriod(const float *samples, std::size_t count, double fs, double fmod) {
    PeriodAmplitude r;
    const std::size_t n = samplesPerPeriod(fs, fmod);
    if (samples == nullptr || n == 0 || count < n) {
        return r;
    }

    // Drift: a periodic signal repeats after n samples, so the difference
    // between the start of the next period and the start of this one is the
    // baseline change over one period, whatever the waveform.
    const std::size_t k = std::min(count - n, n / 8);
    double slope = 0;  // V per sample
    if (k > 0) {
        double head = 0, tail = 0;
        for (std::size_t i = 0; i < k; i++) {
            head += samples[i];
            tail += samples[n + i];
        }
        slope = (tail - head) / double(k) / double(n);
    }

    // Lock-in at f_mod over exactly one period of the drift corrected signal.
    // The cos / sin sums over a whole period are zero, so the offset does not leak.
    const double w = 2.0 * M_PI / double(n);
    const double mid = (double(n) - 1.0) / 2.0;
    double re = 0, im = 0, sum = 0, peak = 0;
    for (std::size_t i = 0; i < n; i++) {
        const double x = samples[i];
        const double y = x - slope * (double(i) - mid);
        re += y * std::cos(w * double(i));
        im += y * std::sin(w * double(i));
        sum += x;
        peak = std::max(peak, std::fabs(x));
    }
    re *= 2.0 / double(n);
    im *= 2.0 / double(n);

    r.valid = true;
    r.amplitude = std::hypot(re, im);
    r.phase = std::atan2(-im, re);
    r.offset = sum / double(n);
    r.peak_abs = peak;
    r.vpp = smoothedVpp(samples, n, n / 64);
    return r;
}

uint32_t chooseDecimation(double adc_rate, double fmod, std::size_t buffer_size, double margin) {
    if (!std::isfinite(adc_rate) || !std::isfinite(fmod) || adc_rate <= 0 || fmod <= 0 || buffer_size == 0 || !(margin > 0)) {
        return 0;
    }
    const double dec = std::ceil(margin * adc_rate / (fmod * double(buffer_size)));
    return uint32_t(std::clamp(dec, 16.0, 65536.0));
}

int triggerPeriods(std::size_t distance, std::size_t n, double tolerance) {
    if (n == 0 || distance == 0) {
        return 0;
    }
    const double periods = double(distance) / double(n);
    const double whole = std::round(periods);
    if (whole < 1 || std::fabs(periods - whole) > tolerance) {
        return 0;
    }
    return int(whole);
}

double relativeAbsorption(double a, double a0) {
    if (!(a0 > 0) || !std::isfinite(a)) {
        return 0;
    }
    return std::clamp((1.0 - a / a0) * 100.0, 0.0, 100.0);
}

const char *stateName(State state) {
    switch (state) {
        case State::STOPPED: return "STOPPED";
        case State::WARMING_UP: return "WARMING_UP";
        case State::NOT_CALIBRATED: return "NOT_CALIBRATED";
        case State::CALIBRATING: return "CALIBRATING";
        case State::MEASURING: return "MEASURING";
        case State::NO_SIGNAL: return "NO_SIGNAL";
        case State::CLIPPED: return "CLIPPED";
        case State::BAD_INPUT: return "BAD_INPUT";
        case State::NO_TRIGGER: return "NO_TRIGGER";
    }
    return "?";
}

const char *calResultName(CalResult result) {
    switch (result) {
        case CalResult::NONE: return "NONE";
        case CalResult::OK: return "OK";
        case CalResult::NO_SIGNAL: return "NO_SIGNAL";
        case CalResult::CLIPPED: return "CLIPPED";
        case CalResult::UNSTABLE: return "UNSTABLE";
        case CalResult::ABORTED: return "ABORTED";
    }
    return "?";
}

/* ---------- calibration file ---------- */

namespace {

/* Writes text to path.tmp, fsyncs and renames it over path. */
bool writeFileAtomic(const std::string &path, const std::string &text) {
    const std::string tmp = path + ".tmp";
    FILE *f = std::fopen(tmp.c_str(), "w");
    if (f == nullptr) {
        return false;
    }
    bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = std::fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    ok = std::fclose(f) == 0 && ok;
    if (!ok || std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return false;
    }
    // The rename itself must survive a power cut (the demo board may be unplugged).
    const auto slash = path.rfind('/');
    const std::string dir = slash == std::string::npos ? "." : (slash == 0 ? "/" : path.substr(0, slash));
    const int fd = open(dir.c_str(), O_RDONLY | O_DIRECTORY);
    if (fd >= 0) {
        fsync(fd);
        close(fd);
    }
    return true;
}

}  // namespace

bool saveCalibration(const std::string &path, const Calibration &cal) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(9);
    out << "# VIGO NDIR calibration\nversion=1\n";
    for (int ch = 0; ch < CHANNELS; ch++) {
        const Baseline &b = cal.ch[ch];
        const std::string k = "ch" + std::to_string(ch + 1) + ".";
        out << k << "valid=" << (b.valid ? 1 : 0) << "\n";
        out << k << "a0=" << b.a0 << "\n";
        out << k << "fmod=" << b.fmod << "\n";
        out << k << "gain=" << b.gain << "\n";
        out << k << "time=" << b.time << "\n";
    }
    return writeFileAtomic(path, out.str());
}

namespace {

template <typename T>
bool parseNumber(const std::string &text, T *value) {
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    T v{};
    in >> v;
    if (in.fail() || !(in >> std::ws).eof()) {
        return false;
    }
    *value = v;
    return true;
}

}  // namespace

bool loadCalibration(const std::string &path, Calibration *cal) {
    *cal = Calibration();
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    Calibration c;
    std::array<int, CHANNELS> flag{};
    int version = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            return false;
        }
        const std::string key = line.substr(0, eq);
        const std::string val = line.substr(eq + 1);
        if (key == "version") {
            if (!parseNumber(val, &version)) {
                return false;
            }
            continue;
        }
        if (key.size() < 5 || key.compare(0, 2, "ch") != 0 || key[3] != '.') {
            continue;  // unknown key: ignored, keeps the format extensible
        }
        const int ch = key[2] - '1';
        if (ch < 0 || ch >= CHANNELS) {
            continue;
        }
        const std::string field = key.substr(4);
        Baseline &b = c.ch[ch];
        bool ok = true;
        if (field == "valid") {
            ok = parseNumber(val, &flag[ch]);
        } else if (field == "a0") {
            ok = parseNumber(val, &b.a0);
        } else if (field == "fmod") {
            ok = parseNumber(val, &b.fmod);
        } else if (field == "gain") {
            ok = parseNumber(val, &b.gain);
        } else if (field == "time") {
            ok = parseNumber(val, &b.time);
        }
        if (!ok) {
            return false;
        }
    }
    if (version != 1) {
        return false;
    }
    for (int ch = 0; ch < CHANNELS; ch++) {
        Baseline &b = c.ch[ch];
        b.valid = flag[ch] == 1 && std::isfinite(b.a0) && b.a0 > 0 && std::isfinite(b.fmod) && b.fmod > 0 && (b.gain == 1 || b.gain == 20);
        if (!b.valid) {
            b = Baseline();
        }
    }
    *cal = c;
    return true;
}

/* ---------- settings file ---------- */

bool validSettings(const Settings &s) {
    for (int g : s.gain) {
        if (g != 1 && g != 20) {
            return false;
        }
    }
    return s.fmod == 1 || s.fmod == 2;
}

bool saveSettings(const std::string &path, const Settings &s) {
    if (!validSettings(s)) {
        return false;
    }
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "# VIGO NDIR settings\nversion=1\n";
    out << "fmod=" << s.fmod << "\n";
    for (int ch = 0; ch < CHANNELS; ch++) {
        out << "ch" << ch + 1 << ".gain=" << s.gain[ch] << "\n";
    }
    return writeFileAtomic(path, out.str());
}

bool loadSettings(const std::string &path, Settings *s) {
    std::ifstream in(path);
    if (!in) {
        return false;
    }
    Settings r;
    int version = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            return false;
        }
        const std::string key = line.substr(0, eq);
        const std::string val = line.substr(eq + 1);
        bool ok = true;
        if (key == "version") {
            ok = parseNumber(val, &version);
        } else if (key == "fmod") {
            ok = parseNumber(val, &r.fmod);
        } else if (key.size() == 8 && key.compare(0, 2, "ch") == 0 && key.compare(3, 5, ".gain") == 0) {
            const int ch = key[2] - '1';
            if (ch >= 0 && ch < CHANNELS) {
                ok = parseNumber(val, &r.gain[ch]);
            }
        }
        if (!ok) {
            return false;
        }
    }
    if (version != 1 || !validSettings(r)) {
        return false;
    }
    *s = r;
    return true;
}

/* ---------- Processor ---------- */

Processor::Processor(const Config &cfg) : m_cfg(cfg) {}

void Processor::setConfig(const Config &cfg) {
    bool changed = !sameFmod(cfg.fmod, m_cfg.fmod) || cfg.gain != m_cfg.gain || cfg.full_scale != m_cfg.full_scale;
    m_cfg = cfg;
    if (changed && m_running) {
        // New modulation or input range: the signal settles again, a running
        // calibration would mix two settings.
        abortCalibration();
        m_warmup_left = m_cfg.warmup_periods;
    }
}

void Processor::setCalibration(const Calibration &cal) {
    m_cal = cal;
}

bool Processor::baselineUsable(int ch) const {
    const Baseline &b = m_cal.ch[ch];
    return b.valid && b.a0 > 0 && sameFmod(b.fmod, m_cfg.fmod) && b.gain == m_cfg.gain[ch];
}

bool Processor::isCalibrated(int ch) const {
    return ch >= 0 && ch < CHANNELS && baselineUsable(ch);
}

void Processor::start() {
    abortCalibration();
    m_running = true;
    m_warmup_left = m_cfg.warmup_periods;
    m_periods = 0;
}

void Processor::stop() {
    abortCalibration();
    m_running = false;
    m_warmup_left = 0;
}

bool Processor::requestCalibration() {
    if (!m_running) {
        return false;
    }
    m_cal_pending = true;
    m_cal_done = 0;
    m_cal_sum.fill(0);
    m_cal_min.fill(0);
    m_cal_max.fill(0);
    m_cal_fail.fill(CalResult::NONE);
    return true;
}

void Processor::abortCalibration() {
    if (m_cal_pending) {
        m_cal_result.fill(CalResult::ABORTED);
    }
    m_cal_pending = false;
    m_cal_done = 0;
}

void Processor::finishCalibration() {
    const int n = std::max(1, m_cfg.cal_periods);
    for (int ch = 0; ch < CHANNELS; ch++) {
        CalResult res = m_cal_fail[ch];
        if (res == CalResult::NONE) {
            const double mean = m_cal_sum[ch] / n;
            const double spread = (m_cal_max[ch] - m_cal_min[ch]) / mean;
            if (spread > m_cfg.cal_max_spread) {
                res = CalResult::UNSTABLE;
            } else {
                res = CalResult::OK;
                Baseline &b = m_cal.ch[ch];
                b.valid = true;
                b.a0 = mean;
                b.fmod = m_cfg.fmod;
                b.gain = m_cfg.gain[ch];
                b.time = m_now;
                m_cal_changed = true;
            }
        }
        m_cal_result[ch] = res;
    }
    m_cal_pending = false;
}

bool Processor::takeCalibrationChanged() {
    bool c = m_cal_changed;
    m_cal_changed = false;
    return c;
}

Result Processor::process(const float *ch1, const float *ch2, std::size_t count, double fs) {
    Result r;
    const float *buf[CHANNELS] = {ch1, ch2};
    for (int ch = 0; ch < CHANNELS; ch++) {
        r.ch[ch].period = measurePeriod(buf[ch], count, fs, m_cfg.fmod);
        r.ch[ch].a0 = baselineUsable(ch) ? m_cal.ch[ch].a0 : 0;
    }
    if (!m_running) {
        m_last = r;
        return r;
    }

    m_periods++;
    const bool warming = m_warmup_left > 0;
    if (warming) {
        m_warmup_left--;
    }
    const bool calibrating = m_cal_pending && !warming;

    for (int ch = 0; ch < CHANNELS; ch++) {
        ChannelResult &c = r.ch[ch];
        const PeriodAmplitude &p = c.period;
        if (!p.valid) {
            c.state = State::BAD_INPUT;
        } else if (warming) {
            c.state = State::WARMING_UP;
        } else if (p.peak_abs >= m_cfg.clip_fraction * m_cfg.full_scale[ch]) {
            c.state = State::CLIPPED;
        } else if (p.amplitude < m_cfg.no_signal_v) {
            c.state = State::NO_SIGNAL;
        } else if (m_cal_pending) {
            c.state = State::CALIBRATING;
        } else if (!baselineUsable(ch)) {
            c.state = State::NOT_CALIBRATED;
        } else {
            c.state = State::MEASURING;
            c.percent = relativeAbsorption(p.amplitude, m_cal.ch[ch].a0);
            c.has_percent = true;
        }

        if (calibrating && m_cal_fail[ch] == CalResult::NONE) {
            switch (c.state) {
                case State::CALIBRATING:
                    m_cal_sum[ch] += p.amplitude;
                    m_cal_min[ch] = m_cal_done == 0 ? p.amplitude : std::min(m_cal_min[ch], p.amplitude);
                    m_cal_max[ch] = m_cal_done == 0 ? p.amplitude : std::max(m_cal_max[ch], p.amplitude);
                    break;
                case State::CLIPPED: m_cal_fail[ch] = CalResult::CLIPPED; break;
                case State::NO_SIGNAL: m_cal_fail[ch] = CalResult::NO_SIGNAL; break;
                default: m_cal_fail[ch] = CalResult::ABORTED; break;
            }
        }
    }

    r.cal_total = m_cal_pending ? m_cfg.cal_periods : 0;
    if (calibrating) {
        m_cal_done++;
        r.cal_done = m_cal_done;
        if (m_cal_done >= m_cfg.cal_periods) {
            finishCalibration();
        }
    } else {
        r.cal_done = m_cal_pending ? m_cal_done : 0;
    }
    r.periods = m_periods;
    r.warmup_left = m_warmup_left;
    m_last = r;
    return r;
}

}  // namespace ndir
