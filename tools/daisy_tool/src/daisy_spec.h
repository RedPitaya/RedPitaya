/**
 * @brief The option table of daisy_tool (the named form) and the fields of its JSON result.
 *
 * No dependency on librp: the table is also built on the build host (golden files, unit tests).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef DAISY_TOOL_SPEC_H
#define DAISY_TOOL_SPEC_H

#include <optional>

#include "rp-cli/board.h"
#include "rp-cli/spec.h"

namespace daisytool {

struct Daisy {
    rp::cli::ToolSpec spec;
    rp::cli::FieldRef trigSync, clockSync, triggerOut, triggerOutSource, adcDebounceS, dacDebounceS, changed;
    rp::cli::FieldRef regExtTrigger, regAdcDebounce, regDacDebounce, regClockTx, regClockRx;
};

auto makeDaisy(const rp::cli::board::Context& ctx) -> Daisy;

// The debouncer of the external trigger, s: [0, 2^20-1 clocks] of the ADC (dac=false) or DAC clock
// (the 20 bit register of librp); nullopt for an unknown model or a model without DAC.
auto debounceRange(const rp::cli::board::Context& ctx, bool dac) -> std::optional<rp::cli::Range>;

// An argument that starts with "--" (not "--" alone) selects the named form; everything else runs
// the old code unchanged.
auto isNamedForm(int argc, char** argv) -> bool;

}  // namespace daisytool

#endif  // DAISY_TOOL_SPEC_H
