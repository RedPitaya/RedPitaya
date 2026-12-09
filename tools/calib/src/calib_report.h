/**
 * @brief The calibration report of calib: both EEPROM zones, their layout, the values per set
 *        and channel, and where they come from (factory, user, default).
 *
 * The bytes of a zone come through a ZoneReader: rp_CalibGetEEPROM on the board, an image in
 * the unit tests. Converting, the defaults and the names of the universal parameters come from
 * the calibration library (rp-hw-calib) in both cases.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef CALIB_REPORT_H
#define CALIB_REPORT_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "calib_spec.h"
#include "rp-cli/output.h"
#include "rp_hw_calib.h"

namespace calibtool {

// The bytes of one zone as rp_CalibGetEEPROM returns them; code: rp_calib_error.
struct ZoneBytes {
    int code = RP_HW_CALIB_OK;
    std::vector<uint8_t> bytes;
};
using ZoneReader = std::function<ZoneBytes(bool factory)>;

// rp_CalibGetEEPROM (reads /sys/bus/i2c/devices/0-0050/eeprom; never writes).
auto boardZoneReader() -> ZoneReader;

// Two gains are the same within this (the conversion between the layouts rounds; a real
// calibration differs from 1.0 by far more).
inline constexpr double kGainTolerance = 1e-5;

struct Param {
    std::optional<int> id;  // universal layouts
    std::string name;
    int32_t value = 0;
};

struct SetValue {
    std::string set;  // adc_lv, adc_hv, adc_lv_ac, adc_hv_ac, dac_x1, dac_x5
    int channel = 1;
    channel_calib_t value{};
    std::optional<channel_filter_t> filter;
};

struct Zone {
    std::string name;  // user, factory
    bool readable = false;
    int readCode = RP_HW_CALIB_OK;
    std::vector<uint8_t> bytes;
    std::optional<int> formatId;
    std::optional<std::string> format;
    std::optional<unsigned> writeCount;
    std::optional<std::string> timestamp;
    std::optional<std::string> commit;
    bool converted = false;  // rp_CalibConvertEEPROM accepted it
    bool broken = true;
    bool acceptedByLibrp = false;  // librp would load it (layout fits the model, not broken)
    std::vector<Param> params;
    rp_calib_params_t calib{};
    std::vector<SetValue> sets;
    std::optional<std::string> source;
};

struct Report {
    std::optional<std::string> model;
    std::string zone;  // user, factory
    Zone user;
    Zone factory;
    std::vector<SetValue> sets;           // of the zone shown (the defaults for a user zone librp rejects)
    std::vector<std::string> setSources;  // per sets[]
    std::string source;
    bool inUse = false;
    std::optional<bool> sameAsFactory;
    std::vector<SetValue> legacyDefaults;
    std::vector<SetValue> universalDefaults;
    std::vector<std::string> warnings;
};

// "v6_universal_fpga" for 6; nullopt for an unknown layout.
auto formatName(int id) -> std::optional<std::string>;
// The old layout librp accepts for the model (1, 2, 3 or 4); 0 for an unknown model.
auto legacyFormatOfModel(int modelId) -> int;
// The sets of a converted calibration, in a fixed order.
auto setsOf(const rp_calib_params_t& calib) -> std::vector<SetValue>;
// Seconds since 2000-01-01 UTC as ISO 8601; nullopt for 0.
auto y2kToIso(uint32_t seconds) -> std::optional<std::string>;

// Reads both zones and compares them. E_HW when the zone to show can not be read.
auto makeReport(const ZoneReader& reader, int modelId, std::optional<std::string> modelName, bool factoryZone) -> Report;

// The result (JSON mode) or the text of the new form.
auto writeReport(const Report& report, const ReportFields& f, rp::cli::Output& out) -> void;

}  // namespace calibtool

#endif  // CALIB_REPORT_H
