/**
 * @brief The option table of the named form of lcr (rp-cli). Needs no librp: the golden files of
 * --describe are made from it on the build host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LCR_SPEC_H
#define LCR_SPEC_H

#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/spec.h"

namespace lcrtool {

using rp::cli::FieldRef;

struct Lcr {
    rp::cli::ToolSpec spec;
    FieldRef frequencyHz, shuntOhm, shuntAuto, correction;
    FieldRef zOhm, phaseDeg, lsH, csF, rsOhm, lpH, cpF, rpOhm, q, d, xsOhm, gpS, bpS, yAbsS, phaseYDeg;
};

// The named form: an argument that starts with "--". Everything else (the positional form, "-s N",
// no arguments) is the old tool, run by the old code unchanged.
auto isNamedForm(int argc, char** argv) -> bool;

// The shunts of the extension module: "auto", "10" .. "1M"; the index of lcrApp (-1 auto, 0..5) and Ohm.
auto shuntChoices() -> const std::vector<std::string>&;
auto shuntIndex(const std::string& choice) -> int;
auto shuntOhm(int index) -> double;

// The LCR meter works on this model (outputs, two inputs, not the 250-12 v1.0/v1.1 that lcrApp refuses).
auto modelSupported(const rp::cli::board::Context& ctx, std::string* why = nullptr) -> bool;

auto makeLcr(const rp::cli::board::Context& ctx) -> Lcr;

}  // namespace lcrtool

#endif  // LCR_SPEC_H
