/**
 * @brief The option table of the profiles tool.
 *
 * No dependency on librp or the hardware-profiles library: the table is also built on the host
 * (the --describe golden files, the unit tests).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef PROFILES_SPEC_H
#define PROFILES_SPEC_H

#include <string>
#include <vector>

#include "rp-cli/spec.h"

namespace profiles {

// The keys of the old "-v KEY" form and their paths in the JSON profile.
struct LegacyKey {
    const char* key;   // "fast_adc_bits"
    const char* path;  // "fast_adc.bits"
};
auto legacyKeys() -> const std::vector<LegacyKey>&;
auto legacyKeyNames() -> std::vector<std::string>;

// The keys the user can override ("-w KEY VALUE", "-r KEY").
auto userKeys() -> const std::vector<std::string>&;

auto makeSpec() -> rp::cli::ToolSpec;

}  // namespace profiles

#endif  // PROFILES_SPEC_H
