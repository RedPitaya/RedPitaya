/**
 * @brief The option table of the profiles tool and the fields of its JSON result.
 *
 * No dependency on librp or the hardware-profiles library: the table is also built on the host
 * (the --describe golden files, the unit tests).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef PROFILES_SPEC_H
#define PROFILES_SPEC_H

#include <string>
#include <utility>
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

using rp::cli::FieldRef;

// The declared fields of the JSON result; the JSON mode writes only through them.
struct ProfileFields {
    // -p (and --json without an action): the profile
    FieldRef modelId, name, eepromModel, eepromValid, mac, zynq, ramMb, oscillatorHz;
    FieldRef fpgaVersion, dtsVersion;
    FieldRef adcChannels, adcRate, adcBits, adcSigned, adcFullScale, adcSpectrumRate, adcLowPass, adcGainLv, adcGainHv;
    FieldRef adcLvHv, adcAcDc, adcFilter, adcSplitTrigger, adc16bit, adcCalibInFpga;
    FieldRef dacChannels, dacRate, dacBits, dacSigned, dacFullScale, dacOutFullScale, dacLowPass, dacGenMin, dacGenMax;
    FieldRef dacGainX5, dacLoad50, dacTempProtection;
    FieldRef slowAdcBits, slowAdcSigned, slowAdcFullScale, slowDacBits, slowDacSigned, slowDacFullScale;
    FieldRef extLevel, extFullScale, extSigned;
    FieldRef gpioN, gpioP;
    FieldRef e3Present, e3HsGpio, e3HsRate, e3Qspi;
    FieldRef daisy, pll, attenuator, dma094, xstreaming, fastCalibration;
    struct User {
        FieldRef def, overridden, value;
    };
    std::vector<std::pair<std::string, User>> user;  // in the order of userKeys()
    // the other actions
    FieldRef fpga, modelName, modelIdOnly, checkValid;
    FieldRef valueKey, valueValue;
    struct KeyState {
        FieldRef key, value, def, overridden;
    };
    KeyState write, remove;
    // --status: who holds the board (rp-cli-board fpga.h, locks.h, lease.h)
    struct Status {
        FieldRef image, base, md5, loadedAt, custom, applied;
        FieldRef webRunning, webId, webTitle, webSince;
        FieldRef scpi, streaming;
        FieldRef leaseOwner, leaseClient, leasePurpose, leaseSince, leaseUntil, leaseActive, leaseRemainingS, leaseYours;
        FieldRef locks, free, holders;
    };
    Status status;
};

struct Profiles {
    rp::cli::ToolSpec spec;
    ProfileFields fields;
};

auto makeProfiles() -> Profiles;

}  // namespace profiles

#endif  // PROFILES_SPEC_H
