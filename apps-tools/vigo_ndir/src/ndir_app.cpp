#include "ndir_app.h"

#include <algorithm>
#include <ctime>
#include <filesystem>

namespace ndir {

namespace {

using Clock = std::chrono::steady_clock;

/* Poll interval of the worker while it waits for an edge or for samples. */
constexpr auto POLL = std::chrono::milliseconds(5);
/* No edge for this many periods: NO TRIGGER. */
constexpr double TRIGGER_TIMEOUT_PERIODS = 2.5;

/* Approximate full scale before the hardware is configured (stopped state). */
Config configFor(const Config &base, const Settings &s) {
    Config c = base;
    c.fmod = s.fmod;
    for (int ch = 0; ch < CHANNELS; ch++) {
        c.gain[ch] = s.gain[ch];
        c.full_scale[ch] = s.gain[ch] == 1 ? 1.0 : 20.0;
    }
    return c;
}

double seconds(Clock::duration d) {
    return std::chrono::duration<double>(d).count();
}

}  // namespace

App::~App() {
    exit();
}

bool App::init(const std::string &config_dir) {
    std::error_code ec;
    std::filesystem::create_directories(config_dir, ec);
    m_settings_path = config_dir + "/settings.conf";
    m_calibration_path = config_dir + "/calibration.conf";

    m_board = readBoardInfo();
    loadSettings(m_settings_path, &m_settings);  // defaults when missing
    Calibration cal;
    loadCalibration(m_calibration_path, &cal);    // not calibrated when missing
    m_proc.setCalibration(cal);
    m_proc.setConfig(configFor(m_proc.config(), m_settings));

    if (!m_mod.init()) {
        setError("modulation pin setup failed");
    }
    m_exit = false;
    publish();
    m_thread = std::thread(&App::worker, this);
    return true;
}

void App::exit() {
    m_exit = true;
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_mod.stop();  // emitter off whatever happened in the worker
}

void App::setRunning(bool run) {
    std::lock_guard<std::mutex> lock(m_cmd_mutex);
    m_cmd_run = run;
}

void App::requestCalibration() {
    std::lock_guard<std::mutex> lock(m_cmd_mutex);
    m_cmd_calibrate = true;
}

void App::setSettings(const Settings &s) {
    if (!validSettings(s)) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_cmd_mutex);
    m_cmd_settings = s;
}

Snapshot App::snapshot() {
    std::lock_guard<std::mutex> lock(m_snap_mutex);
    return m_snap;
}

void App::setError(const std::string &e) {
    m_error = e;
    fprintf(stderr, "vigo_ndir: %s\n", e.c_str());
}

void App::publish() {
    std::lock_guard<std::mutex> lock(m_snap_mutex);
    Snapshot &s = m_snap;
    s.board = m_board;
    s.settings = m_settings;
    s.running = m_running;
    s.emitter = m_mod.running();
    s.trigger_ok = m_trigger_ok;
    s.seq = m_seq;
    s.triggers = m_triggers;
    s.missed = m_missed;
    s.trigger_timeouts = m_timeouts;
    s.fs = m_acq.fs();
    s.decimation = m_acq.decimation();
    s.period_samples = m_acq.periodSamples();
    s.result = m_result;
    for (int ch = 0; ch < CHANNELS; ch++) {
        s.cal_result[ch] = m_proc.lastCalResult(ch);
        s.baseline[ch] = m_proc.isCalibrated(ch) ? m_proc.calibration().ch[ch] : Baseline();
    }
    s.error = m_error;
}

void App::applyCommands() {
    std::optional<bool> run;
    std::optional<Settings> settings;
    bool calibrate = false;
    {
        std::lock_guard<std::mutex> lock(m_cmd_mutex);
        run.swap(m_cmd_run);
        settings.swap(m_cmd_settings);
        std::swap(calibrate, m_cmd_calibrate);
    }
    if (!run && !settings && !calibrate) {
        return;
    }

    bool restart = false;
    if (settings && (settings->fmod != m_settings.fmod || settings->gain != m_settings.gain)) {
        m_settings = *settings;
        if (!saveSettings(m_settings_path, m_settings)) {
            setError("cannot save " + m_settings_path);
        }
        m_proc.setConfig(configFor(m_proc.config(), m_settings));
        restart = m_running;  // new decimation, gain or modulation
    }
    if (run && *run != m_running) {
        if (*run) {
            startRun();
        } else {
            stopRun();
        }
    } else if (restart) {
        startRun();
    }
    if (calibrate) {
        m_proc.requestCalibration();  // ignored while stopped
    }
    publish();
}

void App::startRun() {
    m_mod.stop();
    m_error.clear();
    Config cfg = m_proc.config();
    std::string err;
    if (!m_acq.configure(m_board, m_settings, &cfg, &err)) {
        setError("acquisition setup: " + err);
        stopRun();
        return;
    }
    m_proc.setConfig(cfg);
    m_proc.start();
    const std::size_t count = m_acq.periodSamples() + m_acq.periodSamples() / 8;
    m_buf1.assign(count, 0.0f);
    m_buf2.assign(count, 0.0f);
    m_running = true;
    m_have_prev = false;
    m_trigger_ok = false;
    m_triggers = m_missed = m_timeouts = 0;
    m_result = Result();
    for (auto &c : m_result.ch) {
        c.state = State::WARMING_UP;
    }
    m_last_edge = Clock::now();
    m_mod.start(m_settings.fmod);  // first rising edge now
}

void App::stopRun() {
    m_mod.stop();  // emitter off first
    m_acq.stop();
    m_proc.stop();
    m_running = false;
    m_trigger_ok = false;
    m_have_prev = false;
    m_result = Result();
}

void App::processPeriod(uint32_t start, Clock::time_point start_seen) {
    const std::size_t n = m_acq.periodSamples();
    const std::size_t count = std::min(n + n / 8, m_buf1.size());
    const double period = 1.0 / m_settings.fmod;

    // The drift tail is the start of the next period: wait until it is written.
    const auto deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(0.5 * period));
    std::size_t written = m_acq.writtenSince(start);
    while (written < count) {
        if (Clock::now() > deadline || m_exit) {
            m_missed++;
            return;
        }
        std::this_thread::sleep_for(POLL);
        written = m_acq.writtenSince(start);
    }
    // The write pointer alone cannot show a wrap of the whole ring (worker
    // stalled for longer than the buffer): check the time since the edge at
    // start was polled; the poll lag (about POLL) is inside the n / 4 margin.
    const double ring_s = double(BUFFER_SIZE - n / 4) / m_acq.fs();
    if (written + n / 4 > BUFFER_SIZE || seconds(Clock::now() - start_seen) > ring_s) {
        m_missed++;  // too late: the ADC is about to overwrite the period
        return;
    }

    m_proc.setTime(int64_t(std::time(nullptr)));
    if (m_acq.read(start, count, m_buf1.data(), m_buf2.data())) {
        m_result = m_proc.process(m_buf1.data(), m_buf2.data(), count, m_acq.fs());
    } else {
        setError("ADC read failed");
        m_result = m_proc.process(nullptr, nullptr, 0, m_acq.fs());  // BAD_INPUT
    }
    if (m_proc.takeCalibrationChanged() && !saveCalibration(m_calibration_path, m_proc.calibration())) {
        setError("cannot save " + m_calibration_path);
    }
    m_seq++;
}

void App::worker() {
    while (!m_exit) {
        applyCommands();
        if (!m_running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }

        const double period = 1.0 / m_settings.fmod;
        uint32_t wp_trig = 0;
        if (!m_acq.pollTrigger(&wp_trig)) {
            if (seconds(Clock::now() - m_last_edge) > TRIGGER_TIMEOUT_PERIODS * period) {
                // No edge on DIO0_P: the trigger input does not see the modulation.
                m_trigger_ok = false;
                m_have_prev = false;
                m_timeouts++;
                m_proc.abortCalibration();  // must not span the gap
                for (auto &c : m_result.ch) {
                    c.state = State::NO_TRIGGER;
                    c.has_percent = false;
                    c.percent = 0;
                    c.period.valid = false;  // no stale amplitude on the page
                }
                m_result.cal_done = 0;
                m_result.cal_total = 0;
                m_last_edge = Clock::now();
                publish();
            }
            std::this_thread::sleep_for(POLL);
            continue;
        }

        const Clock::time_point prev_seen = m_last_edge;
        m_last_edge = Clock::now();
        m_trigger_ok = true;
        m_triggers++;
        std::this_thread::sleep_for(POLL);  // let the FPGA finish the trigger delay
        m_acq.rearm();

        if (m_have_prev) {
            const std::size_t distance = (wp_trig + BUFFER_SIZE - m_prev) % BUFFER_SIZE;
            const int periods = triggerPeriods(distance, m_acq.periodSamples());
            if (periods == 1) {
                processPeriod(m_prev, prev_seen);
            } else if (periods > 1) {
                m_missed += uint64_t(periods - 1);
            } else {
                m_missed++;  // spurious or jittered edge: the period is lost, resynchronise on this one
            }
        }
        m_prev = wp_trig;
        m_have_prev = true;
        publish();
    }
    if (m_running) {
        stopRun();
    }
    publish();
}

}  // namespace ndir
