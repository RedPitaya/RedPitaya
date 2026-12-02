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

struct Acquire {
    rp::cli::ToolSpec spec;
    rp::cli::files::OutputDecl out;
    rp::cli::stats::Fields stats;
    // capture.*
    rp::cli::FieldRef samples, decimation, rateHz, trigger, levelV, preTrigger, waitedS, axi, bits16, calibration, split;
    // channels[].*
    rp::cli::FieldRef channel, gain, coupling, chTrigger, chLevelV, chWaitedS;
};

auto makeAcquire(const rp::cli::board::Context& ctx) -> Acquire;

// The trigger sources of the model: now, ch1_pe, ch1_ne, ch1_ae, ..., ext_pe, ext_ne, ext_ae.
auto triggerChoices(const rp::cli::board::Context& ctx) -> std::vector<std::string>;

}  // namespace acqtool

#endif  // ACQ_SPEC_H
