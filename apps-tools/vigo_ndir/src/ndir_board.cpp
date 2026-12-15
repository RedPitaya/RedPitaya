#include "ndir_board.h"

#include <chrono>

#include "rp_hw-profiles.h"

namespace ndir {

namespace {

/* Debounce of the external trigger: the 3.3 V GPIO edge is clean, 500 us is the RP default. */
constexpr double TRIGGER_DEBOUNCE_US = 500;
/* Samples the FPGA counts after a trigger; the next trigger is enabled after them. */
constexpr uint32_t TRIGGER_DELAY_SAMPLES = 16;
/* SIGNALlab 250-12: comparator level of the TRIG connector. Well inside a 0 / 3.3 V
 * signal, and below the +-0.9 V bench square from another board's output. */
constexpr float EXT_TRIGGER_LEVEL_V = 0.5f;

const rp_channel_t CHANNEL[CHANNELS] = {RP_CH_1, RP_CH_2};

}  // namespace

BoardInfo readBoardInfo() {
    BoardInfo b;
    char *name = nullptr;
    b.name = (rp_HPGetModelName(&name) == RP_HP_OK && name != nullptr) ? name : "unknown board";
    uint32_t rate = 0;
    if (rp_HPGetBaseFastADCSpeedHz(&rate) == RP_HP_OK && rate > 0) {
        b.adc_rate = rate;
    }
    b.lv_hv = rp_HPGetFastADCIsLV_HVOrDefault();
    b.ac_dc = rp_HPGetFastADCIsAC_DCOrDefault();
    b.ext_trig_level = rp_HPGetIsExternalTriggerLevelPresentOrDefault();
    b.adc_channels = rp_HPGetFastADCChannelsCountOrDefault();
    return b;
}

/* ---------- Modulator ---------- */

Modulator::~Modulator() {
    stop();
}

bool Modulator::init() {
    bool ok = rp_DpinSetDirection(MODULATION_PIN, RP_OUT) == RP_OK;
    ok = rp_DpinSetState(MODULATION_PIN, RP_LOW) == RP_OK && ok;
    return ok;
}

void Modulator::start(double fmod) {
    stop();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_stop = false;
    }
    m_thread = std::thread(&Modulator::loop, this, fmod);
}

void Modulator::stop() {
    if (m_thread.joinable()) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_stop = true;
        }
        m_cv.notify_all();
        m_thread.join();
    }
    rp_DpinSetState(MODULATION_PIN, RP_LOW);
}

void Modulator::loop(double fmod) {
    using clock = std::chrono::steady_clock;
    const auto half = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(0.5 / fmod));
    rp_DpinSetDirection(MODULATION_PIN, RP_OUT);
    bool high = true;
    rp_DpinSetState(MODULATION_PIN, RP_HIGH);
    // Absolute deadlines: the period does not drift with the wake-up latency.
    auto next = clock::now() + half;
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_stop) {
        if (m_cv.wait_until(lock, next, [this] { return m_stop; })) {
            break;
        }
        high = !high;
        rp_DpinSetState(MODULATION_PIN, high ? RP_HIGH : RP_LOW);
        next += half;
    }
    rp_DpinSetState(MODULATION_PIN, RP_LOW);
}

/* ---------- Acquirer ---------- */

bool Acquirer::configure(const BoardInfo &board, const Settings &settings, Config *cfg, std::string *error) {
    auto fail = [&](const char *what, int code) {
        if (error != nullptr) {
            *error = std::string(what) + " failed (" + std::to_string(code) + ")";
        }
        return false;
    };

    rp_AcqStop();
    int rc = rp_AcqReset();
    if (rc != RP_OK) {
        return fail("rp_AcqReset", rc);
    }

    m_dec = chooseDecimation(board.adc_rate, settings.fmod, BUFFER_SIZE);
    if (m_dec == 0) {
        return fail("decimation", 0);
    }
    if ((rc = rp_AcqSetDecimationFactor(m_dec)) != RP_OK) {
        return fail("rp_AcqSetDecimationFactor", rc);
    }
    uint32_t dec = 0;
    if (rp_AcqGetDecimationFactor(&dec) == RP_OK && dec != 0) {
        m_dec = dec;
    }
    m_fs = board.adc_rate / double(m_dec);
    m_n = samplesPerPeriod(m_fs, settings.fmod);
    if (m_n == 0 || m_n >= BUFFER_SIZE) {
        return fail("period length", int(m_n));
    }
    rp_AcqSetAveraging(true);  // box car over the decimation: anti aliasing

    for (int ch = 0; ch < CHANNELS; ch++) {
        if (board.ac_dc) {
            rp_AcqSetAC_DC(CHANNEL[ch], RP_DC);  // the 1-2 Hz signal must pass
        }
        float full_scale = settings.gain[ch] == 1 ? 1.0f : 20.0f;
        if (board.lv_hv) {
            // 125-xx / 65-16: tells the API the jumper position (calibration).
            // SIGNALlab 250-12: switches the input attenuator.
            rc = rp_AcqSetGain(CHANNEL[ch], settings.gain[ch] == 1 ? RP_LOW : RP_HIGH);
            if (rc != RP_OK) {
                return fail("rp_AcqSetGain", rc);
            }
        }
        float v = 0;
        if (rp_AcqGetGainV(CHANNEL[ch], &v) == RP_OK && v > 0) {
            full_scale = v;
        }
        cfg->full_scale[ch] = full_scale;
        cfg->gain[ch] = settings.gain[ch];
    }
    cfg->fmod = settings.fmod;

    if (board.ext_trig_level) {
        rp_SetExternalTriggerLevel(EXT_TRIGGER_LEVEL_V);
    }
    rp_AcqSetExtTriggerDebouncerUs(TRIGGER_DEBOUNCE_US);
    if ((rc = rp_AcqSetArmKeep(true)) != RP_OK) {
        return fail("rp_AcqSetArmKeep", rc);
    }
    if ((rc = rp_AcqSetTriggerDelayDirect(TRIGGER_DELAY_SAMPLES)) != RP_OK) {
        return fail("rp_AcqSetTriggerDelayDirect", rc);
    }
    if ((rc = rp_AcqStart()) != RP_OK) {
        return fail("rp_AcqStart", rc);
    }
    rearm();
    return true;
}

void Acquirer::stop() {
    rp_AcqSetTriggerSrc(RP_TRIG_SRC_DISABLED);
    rp_AcqStop();
    rp_AcqSetArmKeep(false);
}

bool Acquirer::pollTrigger(uint32_t *wp_trig) {
    rp_acq_trig_src_t src = RP_TRIG_SRC_EXT_PE;
    if (rp_AcqGetTriggerSrc(&src) != RP_OK || src != RP_TRIG_SRC_DISABLED) {
        return false;  // the FPGA clears the source when the trigger fires
    }
    return rp_AcqGetWritePointerAtTrig(wp_trig) == RP_OK;
}

void Acquirer::rearm() {
    rp_AcqUnlockTrigger();
    rp_AcqSetTriggerSrc(RP_TRIG_SRC_EXT_PE);
}

std::size_t Acquirer::writtenSince(uint32_t pos) {
    uint32_t wp = 0;
    if (rp_AcqGetWritePointer(&wp) != RP_OK) {
        return 0;
    }
    return (wp + BUFFER_SIZE - pos) % BUFFER_SIZE;
}

bool Acquirer::read(uint32_t pos, std::size_t count, float *ch1, float *ch2) {
    float *out[CHANNELS] = {ch1, ch2};
    for (int ch = 0; ch < CHANNELS; ch++) {
        uint32_t size = uint32_t(count);
        if (rp_AcqGetDataV(CHANNEL[ch], pos % BUFFER_SIZE, &size, out[ch]) != RP_OK || size != count) {
            return false;
        }
    }
    return true;
}

}  // namespace ndir
