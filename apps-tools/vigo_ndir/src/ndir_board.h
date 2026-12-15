/**
 * VIGO NDIR demo: Red Pitaya hardware access.
 *
 * Modulator: 50 % square wave on an extension pin (DIO0_P, E1 pin 3), low when
 * stopped. The same pin is the external trigger input of the acquisition: the
 * FPGA reads the pad also while it is driven as an output (D16, checked on
 * rp30), so no jumper is needed.
 *
 * Acquirer: IN1 and IN2 in arm keep mode: the ADC ring buffer is written all the
 * time, and every rising edge of the modulation latches the write pointer. The
 * period between two edges is then read from the ring while the ADC goes on.
 */

#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

#include "ndir_processing.h"
#include "rp.h"

namespace ndir {

constexpr rp_dpin_t MODULATION_PIN = RP_DIO0_P;

struct BoardInfo {
    std::string name;            // e.g. "STEMlab 125-14 v1.1"
    double adc_rate = 125e6;     // fast_adc_rate, Hz
    bool lv_hv = false;          // input range jumpers / attenuator (is_LV_HV_mode)
    bool ac_dc = false;          // AC/DC coupling switch (is_AC_DC_mode, SIGNALlab 250-12)
    bool ext_trig_level = false; // external trigger with a level (SIGNALlab 250-12)
    int adc_channels = 2;
};

BoardInfo readBoardInfo();

/* Square wave at fmod on MODULATION_PIN in its own thread. */
class Modulator {
public:
    Modulator() = default;
    ~Modulator();
    Modulator(const Modulator &) = delete;
    Modulator &operator=(const Modulator &) = delete;

    /* Pin as output, low. */
    bool init();
    /* Starts with a rising edge now. Restarts if already running. */
    void start(double fmod);
    /* Stops and leaves the pin low (emitter off). */
    void stop();
    bool running() const { return m_thread.joinable(); }

private:
    void loop(double fmod);

    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_stop = false;
};

/* Arm keep acquisition of IN1 / IN2 triggered by the modulation edges. */
class Acquirer {
public:
    /*
     * Resets the acquisition and sets decimation, gains, coupling, arm keep and
     * the external trigger. fs and n (samples per period) are returned; the
     * full scale per channel goes into cfg.
     */
    bool configure(const BoardInfo &board, const Settings &settings, Config *cfg, std::string *error);
    void stop();

    /* True once after a rising edge; wp_trig is the write pointer at the edge. */
    bool pollTrigger(uint32_t *wp_trig);
    /* Allows the next edge to trigger again. */
    void rearm();
    /* Samples written since pos (mod buffer size). */
    std::size_t writtenSince(uint32_t pos);
    /* count samples of IN1 and IN2 from pos (wraps in the ring). */
    bool read(uint32_t pos, std::size_t count, float *ch1, float *ch2);

    double fs() const { return m_fs; }
    std::size_t periodSamples() const { return m_n; }
    uint32_t decimation() const { return m_dec; }

private:
    double m_fs = 0;
    std::size_t m_n = 0;
    uint32_t m_dec = 0;
};

constexpr std::size_t BUFFER_SIZE = ADC_BUFFER_SIZE;

}  // namespace ndir
