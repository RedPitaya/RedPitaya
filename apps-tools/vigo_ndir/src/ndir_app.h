/**
 * VIGO NDIR demo: application controller.
 *
 * One worker thread owns the acquisition and the Processor: it waits for the
 * modulation edges, reads one period of IN1 / IN2 per edge, processes it and
 * publishes a Snapshot. The web layer (main.cpp) only posts commands and
 * copies snapshots; it never touches the hardware.
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "ndir_board.h"
#include "ndir_processing.h"

namespace ndir {

struct Snapshot {
    BoardInfo board;
    Settings settings;
    bool running = false;
    bool emitter = false;            // modulation on
    bool trigger_ok = false;         // an edge arrived within the last 2.5 periods
    uint64_t seq = 0;                // processed periods since the app started
    uint64_t triggers = 0;           // edges since RUN
    uint64_t missed = 0;             // periods lost (late reads, missing edges) since RUN
    uint64_t trigger_timeouts = 0;   // 2.5 periods without an edge, since RUN
    double fs = 0;                   // sample rate, Hz
    uint32_t decimation = 0;
    std::size_t period_samples = 0;
    Result result;                   // last processed period
    std::array<CalResult, CHANNELS> cal_result{};
    std::array<Baseline, CHANNELS> baseline{};  // usable baselines (valid false otherwise)
    std::string error;               // last hardware or file error, empty if none
};

class App {
public:
    App() = default;
    ~App();

    /* Hardware init, settings and calibration from config_dir, worker start. */
    bool init(const std::string &config_dir);
    /* Worker stop, emitter off. */
    void exit();

    void setRunning(bool run);
    void requestCalibration();
    void setSettings(const Settings &s);

    Snapshot snapshot();

private:
    void worker();
    void applyCommands();
    void startRun();
    void stopRun();
    /* start = write pointer at the previous edge, start_seen = when that edge was polled. */
    void processPeriod(uint32_t start, std::chrono::steady_clock::time_point start_seen);
    void publish();
    void setError(const std::string &e);

    std::string m_settings_path;
    std::string m_calibration_path;

    // Commands from the web layer.
    std::mutex m_cmd_mutex;
    std::optional<bool> m_cmd_run;
    std::optional<Settings> m_cmd_settings;
    bool m_cmd_calibrate = false;

    // Published state.
    std::mutex m_snap_mutex;
    Snapshot m_snap;

    // Worker state.
    std::thread m_thread;
    std::atomic<bool> m_exit{false};
    BoardInfo m_board;
    Settings m_settings;
    Processor m_proc;
    Modulator m_mod;
    Acquirer m_acq;
    bool m_running = false;
    bool m_have_prev = false;
    uint32_t m_prev = 0;
    uint64_t m_seq = 0;
    uint64_t m_triggers = 0;
    uint64_t m_missed = 0;
    uint64_t m_timeouts = 0;
    bool m_trigger_ok = false;
    std::chrono::steady_clock::time_point m_last_edge;
    Result m_result;
    std::string m_error;
    std::vector<float> m_buf1, m_buf2;
};

}  // namespace ndir
