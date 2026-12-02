/**
 * @brief The option table of dio: digital pins, LEDs, slow analog inputs and outputs.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef DIO_SPEC_H
#define DIO_SPEC_H

#include <optional>
#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/spec.h"

namespace diotool {

// pins[] of get, set, dir, reset
struct PinFields {
    rp::cli::FieldRef name, direction, level;
};

struct Dio {
    rp::cli::ToolSpec spec;
    PinFields get, set, dir, reset;
    // pulse
    rp::cli::FieldRef pulsePin, pulseActive, pulseCount, pulseWidthS, pulsePeriodS, pulseTookS;
    // wait
    rp::cli::FieldRef waitPin, waitLevel, waitWaitedS;
    // watch
    rp::cli::FieldRef watchDurationS, watchPolls, watchStartName, watchStartLevel, watchChangeTimeS, watchChangeName, watchChangeLevel, watchTruncated;
    // ain, aout
    rp::cli::FieldRef ainName, ainValueV, ainRaw;
    rp::cli::FieldRef aoutName, aoutValueV, aoutRaw, aoutMinV, aoutMaxV;
};

auto makeDio(const rp::cli::board::Context& ctx) -> Dio;

// The digital pins of the model: LED0..LED7, DIO0_P.., DIO0_N..
auto digitalPins(const rp::cli::board::Context& ctx) -> std::vector<std::string>;
// AIN0..AIN3, AOUT0..AOUT3 by the model
auto analogInputs(const rp::cli::board::Context& ctx) -> std::vector<std::string>;
auto analogOutputs(const rp::cli::board::Context& ctx) -> std::vector<std::string>;

// "LED3" -> 3, "DIO2_P" -> 10, "DIO2_N" -> 21 (rp_dpin_t); nullopt for another name
auto dpinOf(const std::string& name) -> std::optional<int>;
auto isLed(const std::string& name) -> bool;

}  // namespace diotool

#endif  // DIO_SPEC_H
