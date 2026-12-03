/**
 * @brief The option table of rp-acquire.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef ACQ_SPEC_H
#define ACQ_SPEC_H

#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/files.h"
#include "rp-cli/spec.h"
#include "rp-cli/stats.h"

namespace acqtool {

using rp::cli::FieldRef;

// The settings of a capture: capture.* and channels[].* (the same names for capture and series).
struct SettingsFields {
    FieldRef samples, decimation, rateHz, trigger, levelV, preTrigger, axi, bits16, calibration, split, averaging;
    FieldRef channel, gain, coupling, chTrigger, chLevelV;
};

// One capture: capture.waited_s, capture.trigger_time_ns, channels[] waits and summaries.
struct CaptureFields {
    SettingsFields settings;
    FieldRef waitedS, triggerTimeNs, chWaitedS, chTriggerTimeNs;
    rp::cli::stats::Fields stats;
};

// A series: the settings, then series[] with a summary per input of every capture.
struct SeriesFields {
    SettingsFields settings;
    FieldRef count, intervalS;
    FieldRef index, triggerTimeNs, triggerOffsetS, waitedS, chChannel;
    rp::cli::stats::Fields stats;
};

// What the acquisition does now, from the FPGA registers.
struct StatusFields {
    FieldRef image, busyBy, triggerSource, triggerState, split, decimation, averaging, bufferFull, triggerOut;
    FieldRef axiUser, axiChannel, axiStart, axiEnd;
};

struct Acquire {
    rp::cli::ToolSpec spec;
    rp::cli::files::OutputDecl out;        // --out and files[] of capture
    rp::cli::files::OutputDecl seriesOut;  // files[] of series
    CaptureFields capture;
    SeriesFields series;
    StatusFields status;
};

auto makeAcquire(const rp::cli::board::Context& ctx) -> Acquire;

// The trigger sources of the model: now, ch1_pe, ch1_ne, ch1_ae, ..., ext_pe, ext_ne, ext_ae,
// awg_pe, awg_ne, awg_ae (the start of the generator, on models with outputs).
auto triggerChoices(const rp::cli::board::Context& ctx) -> std::vector<std::string>;

}  // namespace acqtool

#endif  // ACQ_SPEC_H
