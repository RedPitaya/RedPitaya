// VIGO NDIR gas detection demo: web application back end.
//
// The page sets NDIR_RUN, NDIR_CALIBRATE (a counter: every new value is one
// request), NDIR_GAIN_IN1/2 and NDIR_FMOD; everything else is read only state
// from the controller (ndir_app.h), copied every parameter interval.

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>

#include "main.h"
#include "ndir_app.h"
#include "rp.h"
#include "version.h"
#include "web/rp_client.h"

namespace {

constexpr char CONFIG_DIR[] = "/root/.config/redpitaya/apps/vigo_ndir";

std::unique_ptr<ndir::App> g_app;

// Requests from the page.
CBooleanParameter p_run("NDIR_RUN", CBaseParameter::RW, false, 0);
CIntParameter p_calibrate("NDIR_CALIBRATE", CBaseParameter::RW, 0, 0, 0, 1 << 30);
CIntParameter p_gain_in1("NDIR_GAIN_IN1", CBaseParameter::RW, 20, 0, 1, 20);
CIntParameter p_gain_in2("NDIR_GAIN_IN2", CBaseParameter::RW, 20, 0, 1, 20);
CIntParameter p_fmod("NDIR_FMOD", CBaseParameter::RW, 1, 0, 1, 2);

// Board.
CStringParameter p_board_name("BOARD_NAME", CBaseParameter::RO, "", 0);
CBooleanParameter p_has_lv_hv("NDIR_HAS_LV_HV", CBaseParameter::RO, false, 0);

// Run state.
CBooleanParameter p_running("NDIR_RUNNING", CBaseParameter::RO, false, 0);
CBooleanParameter p_emitter("NDIR_EMITTER", CBaseParameter::RO, false, 0);
CBooleanParameter p_trigger_ok("NDIR_TRIGGER_OK", CBaseParameter::RO, false, 0);
CIntParameter p_seq("NDIR_SEQ", CBaseParameter::RO, 0, 0, 0, INT32_MAX);
CIntParameter p_triggers("NDIR_TRIGGERS", CBaseParameter::RO, 0, 0, 0, INT32_MAX);
CIntParameter p_missed("NDIR_MISSED", CBaseParameter::RO, 0, 0, 0, INT32_MAX);
CIntParameter p_trig_timeouts("NDIR_TRIG_TIMEOUTS", CBaseParameter::RO, 0, 0, 0, INT32_MAX);
CIntParameter p_warmup_left("NDIR_WARMUP_LEFT", CBaseParameter::RO, 0, 0, 0, 1000);
CIntParameter p_cal_done("NDIR_CAL_DONE", CBaseParameter::RO, 0, 0, 0, 1000);
CIntParameter p_cal_total("NDIR_CAL_TOTAL", CBaseParameter::RO, 0, 0, 0, 1000);
CFloatParameter p_fs("NDIR_FS", CBaseParameter::RO, 0, 0, 0, 1e9);
CIntParameter p_decimation("NDIR_DECIMATION", CBaseParameter::RO, 0, 0, 0, 1 << 20);
CStringParameter p_error("NDIR_ERROR", CBaseParameter::RO, "", 0);

// Per channel: IN1 = CO2, IN2 = butane.
struct ChannelParams {
    CStringParameter state;
    CFloatParameter percent;     // -1 when there is no valid value
    CFloatParameter amp_mv;      // lock-in amplitude of the last period
    CFloatParameter vpp_mv;
    CFloatParameter offset_v;
    CFloatParameter a0_mv;       // baseline in use, 0 if not calibrated
    CIntParameter cal_time;      // unix time of the baseline, 0 if none
    CStringParameter cal_result;

    explicit ChannelParams(const std::string &in)
        : state("NDIR_" + in + "_STATE", CBaseParameter::RO, "STOPPED", 0),
          percent("NDIR_" + in + "_PERCENT", CBaseParameter::RO, -1, 0, -1, 100),
          amp_mv("NDIR_" + in + "_AMP_MV", CBaseParameter::RO, 0, 0, 0, 1e6),
          vpp_mv("NDIR_" + in + "_VPP_MV", CBaseParameter::RO, 0, 0, 0, 1e6),
          offset_v("NDIR_" + in + "_OFFSET_V", CBaseParameter::RO, 0, 0, -1e3, 1e3),
          a0_mv("NDIR_" + in + "_A0_MV", CBaseParameter::RO, 0, 0, 0, 1e6),
          cal_time("NDIR_" + in + "_CAL_TIME", CBaseParameter::RO, 0, 0, 0, INT32_MAX),
          cal_result("NDIR_" + in + "_CAL_RESULT", CBaseParameter::RO, "NONE", 0) {}
};

ChannelParams p_ch[ndir::CHANNELS] = {ChannelParams("IN1"), ChannelParams("IN2")};

int clampInt(uint64_t v) {
    return v > uint64_t(INT32_MAX) ? INT32_MAX : int(v);
}

void showSnapshot(const ndir::Snapshot &s) {
    p_board_name.Value() = s.board.name;
    p_has_lv_hv.Value() = s.board.lv_hv;
    p_running.Value() = s.running;
    p_emitter.Value() = s.emitter;
    p_trigger_ok.Value() = s.trigger_ok;
    p_seq.Value() = clampInt(s.seq);
    p_triggers.Value() = clampInt(s.triggers);
    p_missed.Value() = clampInt(s.missed);
    p_trig_timeouts.Value() = clampInt(s.trigger_timeouts);
    p_warmup_left.Value() = s.result.warmup_left;
    p_cal_done.Value() = s.result.cal_done;
    p_cal_total.Value() = s.result.cal_total;
    p_fs.Value() = float(s.fs);
    p_decimation.Value() = int(s.decimation);
    p_error.Value() = s.error;
    for (int ch = 0; ch < ndir::CHANNELS; ch++) {
        const ndir::ChannelResult &r = s.result.ch[ch];
        ChannelParams &p = p_ch[ch];
        p.state.Value() = ndir::stateName(r.state);
        p.percent.Value() = r.has_percent ? float(r.percent) : -1.0f;
        p.amp_mv.Value() = r.period.valid ? float(r.period.amplitude * 1e3) : 0.0f;
        p.vpp_mv.Value() = r.period.valid ? float(r.period.vpp * 1e3) : 0.0f;
        p.offset_v.Value() = r.period.valid ? float(r.period.offset) : 0.0f;
        p.a0_mv.Value() = s.baseline[ch].valid ? float(s.baseline[ch].a0 * 1e3) : 0.0f;
        p.cal_time.Value() = s.baseline[ch].valid ? int(s.baseline[ch].time) : 0;
        p.cal_result.Value() = ndir::calResultName(s.cal_result[ch]);
    }
}

int toGain(int v) {
    return v <= 1 ? 1 : 20;
}

}  // namespace

const char* rp_app_desc(void) {
    return "Red Pitaya VIGO NDIR gas detection demo.\n";
}

int rp_app_init(void) {
    fprintf(stderr, "Loading vigo_ndir %s-%s.\n", VERSION_STR, REVISION_STR);
    CDataManager::GetInstance()->SetParamInterval(50);
    CDataManager::GetInstance()->SetSignalInterval(50);

    if (rp_Init() != RP_OK) {
        fprintf(stderr, "vigo_ndir: rp_Init failed\n");
        return -1;
    }
    g_app = std::make_unique<ndir::App>();
    g_app->init(CONFIG_DIR);

    // The page starts from the stored settings.
    const ndir::Snapshot s = g_app->snapshot();
    p_gain_in1.Value() = s.settings.gain[0];
    p_gain_in2.Value() = s.settings.gain[1];
    p_fmod.Value() = s.settings.fmod;
    p_run.Value() = false;
    showSnapshot(s);

    // Client status server (port 9091): the page hides its loader once it connects.
    rp_WC_Init();
    return 0;
}

int rp_app_exit(void) {
    fprintf(stderr, "Unloading vigo_ndir %s-%s.\n", VERSION_STR, REVISION_STR);
    if (g_app) {
        g_app->exit();  // modulation stopped, pin low
        g_app.reset();
    }
    rp_Release();
    return 0;
}

void UpdateParams(void) {
    if (g_app) {
        showSnapshot(g_app->snapshot());
    }
}

void OnNewParams(void) {
    if (!g_app) {
        return;
    }
    bool settings_changed = false;
    for (CIntParameter* p : {&p_gain_in1, &p_gain_in2, &p_fmod}) {
        if (p->IsNewValue()) {
            p->Update();
            settings_changed = true;
        }
    }
    if (settings_changed) {
        ndir::Settings s;
        s.gain = {toGain(p_gain_in1.Value()), toGain(p_gain_in2.Value())};
        s.fmod = p_fmod.Value() >= 2 ? 2 : 1;
        p_gain_in1.Value() = s.gain[0];
        p_gain_in2.Value() = s.gain[1];
        p_fmod.Value() = s.fmod;
        g_app->setSettings(s);
    }
    if (p_run.IsNewValue()) {
        p_run.Update();
        g_app->setRunning(p_run.Value());
    }
    if (p_calibrate.IsNewValue()) {
        p_calibrate.Update();
        g_app->requestCalibration();
    }
}

void UpdateSignals(void) {}

void UpdateBinarySignals(void) {}

void PostUpdateSignals(void) {}

void PostUpdateBinarySignals(void) {}

void OnNewSignals(void) {}
