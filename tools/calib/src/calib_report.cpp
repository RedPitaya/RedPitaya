/**
 * @brief The calibration report of calib.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "calib_report.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "rp-cli/error.h"
#include "rp-cli/json.h"
#include "rp_hw-profiles.h"

namespace calibtool {

using rp::cli::Json;

namespace {

// The members of the old layouts (calib_structs.h of rp-hw-calib), in their order.
const std::vector<std::string> kNamesV1 = {
    "fe_ch1_fs_g_hi",    "fe_ch2_fs_g_hi",    "fe_ch1_fs_g_lo",    "fe_ch2_fs_g_lo",    "fe_ch1_lo_offs",    "fe_ch2_lo_offs",
    "be_ch1_fs",         "be_ch2_fs",         "be_ch1_dc_offs",    "be_ch2_dc_offs",    "magic",             "fe_ch1_hi_offs",
    "fe_ch2_hi_offs",    "low_filter_aa_ch1", "low_filter_bb_ch1", "low_filter_pp_ch1", "low_filter_kk_ch1", "low_filter_aa_ch2",
    "low_filter_bb_ch2", "low_filter_pp_ch2", "low_filter_kk_ch2", "hi_filter_aa_ch1",  "hi_filter_bb_ch1",  "hi_filter_pp_ch1",
    "hi_filter_kk_ch1",  "hi_filter_aa_ch2",  "hi_filter_bb_ch2",  "hi_filter_pp_ch2",  "hi_filter_kk_ch2"};

auto namesV2() -> const std::vector<std::string>& {  // 125-14 4 channels (format 3)
    static const std::vector<std::string> names = [] {
        std::vector<std::string> n;
        const char* ch[] = {"chA", "chB", "chC", "chD"};
        for (const char* suffix : {"_g_hi", "_g_low", "_hi_offs", "_low_offs"}) {
            for (const char* c : ch) {
                n.push_back(std::string(c) + suffix);
            }
        }
        for (const char* c : ch) {
            for (const char* mode : {"_hi_", "_low_"}) {
                for (const char* k : {"aa", "bb", "pp", "kk"}) {
                    n.push_back(std::string(c) + mode + k);
                }
            }
        }
        return n;
    }();
    return names;
}

const std::vector<std::string> kNamesV3 = {  // 250-12 (format 2)
    "gen_ch1_g_1",      "gen_ch2_g_1",      "gen_ch1_off_1",     "gen_ch2_off_1",     "gen_ch1_g_5",      "gen_ch2_g_5",
    "gen_ch1_off_5",    "gen_ch2_off_5",    "osc_ch1_g_1_ac",    "osc_ch2_g_1_ac",    "osc_ch1_off_1_ac", "osc_ch2_off_1_ac",
    "osc_ch1_g_1_dc",   "osc_ch2_g_1_dc",   "osc_ch1_off_1_dc",  "osc_ch2_off_1_dc",  "osc_ch1_g_20_ac",  "osc_ch2_g_20_ac",
    "osc_ch1_off_20_ac", "osc_ch2_off_20_ac", "osc_ch1_g_20_dc", "osc_ch2_g_20_dc", "osc_ch1_off_20_dc", "osc_ch2_off_20_dc"};

// Ids of the universal layout (calib_universal.h of rp-hw-calib)
constexpr int kUcHashLow = 100;
constexpr int kUcHashHigh = 101;
constexpr int kUcTimeStamp = 102;

auto isUniversal(int id) -> bool {
    return id >= RP_HW_PACK_ID_V5;
}

auto legacyNames(int formatId) -> const std::vector<std::string>* {
    switch (formatId) {
        case RP_HW_PACK_ID_V1:
        case RP_HW_PACK_ID_V4:
            return &kNamesV1;
        case RP_HW_PACK_ID_V3:
            return &namesV2();
        case RP_HW_PACK_ID_V2:
            return &kNamesV3;
        default:
            return nullptr;
    }
}

auto readI32(const std::vector<uint8_t>& b, size_t at) -> int32_t {
    int32_t v = 0;
    std::memcpy(&v, b.data() + at, sizeof(v));
    return v;
}

auto readU16(const std::vector<uint8_t>& b, size_t at) -> uint16_t {
    uint16_t v = 0;
    std::memcpy(&v, b.data() + at, sizeof(v));
    return v;
}

auto parseParams(Zone& z) -> void {
    const auto& b = z.bytes;
    if (b.size() < 8 || !z.formatId) {
        return;
    }
    if (isUniversal(*z.formatId)) {
        const size_t count = readU16(b, 2);
        for (size_t i = 0; i < count && 8 + i * 6 + 6 <= b.size(); ++i) {
            Param p;
            const uint16_t id = readU16(b, 8 + i * 6);
            p.id = id;
            p.value = readI32(b, 8 + i * 6 + 2);
            std::string name;
            if (rp_GetNameOfUniversalId(id, &name) != RP_HW_CALIB_OK || name.empty()) {
                name = "id_" + std::to_string(id);
            }
            p.name = name;
            z.params.push_back(p);
        }
        return;
    }
    const auto* names = legacyNames(*z.formatId);
    if (names == nullptr) {
        return;
    }
    for (size_t i = 0; i < names->size() && 8 + i * 4 + 4 <= b.size(); ++i) {
        z.params.push_back(Param{std::nullopt, (*names)[i], readI32(b, 8 + i * 4)});
    }
}

auto paramValue(const Zone& z, int id) -> std::optional<int32_t> {
    for (const auto& p : z.params) {
        if (p.id && *p.id == id) {
            return p.value;
        }
    }
    return std::nullopt;
}

auto readZone(const ZoneReader& reader, bool factory, int modelId) -> Zone {
    Zone z;
    z.name = factory ? "factory" : "user";
    ZoneBytes zb = reader(factory);
    z.readCode = zb.code;
    if (zb.code == RP_HW_CALIB_EDM) {
        // the header was read, its layout id is not one librp knows (an empty or foreign zone)
        z.readable = true;
        return z;
    }
    if (zb.code != RP_HW_CALIB_OK || zb.bytes.size() < 8) {
        return z;
    }
    z.readable = true;
    z.bytes = std::move(zb.bytes);
    z.formatId = z.bytes[0];
    z.format = formatName(z.bytes[0]);
    z.writeCount = z.bytes[1];
    parseParams(z);
    if (isUniversal(*z.formatId)) {
        if (const auto ts = paramValue(z, kUcTimeStamp)) {
            z.timestamp = y2kToIso(static_cast<uint32_t>(*ts));
        }
        const auto lo = paramValue(z, kUcHashLow);
        const auto hi = paramValue(z, kUcHashHigh);
        if (lo && hi && (*lo != 0 || *hi != 0)) {
            char buf[24];
            std::snprintf(buf, sizeof(buf), "%llx",
                          static_cast<unsigned long long>((static_cast<uint64_t>(static_cast<uint32_t>(*hi)) << 32) | static_cast<uint32_t>(*lo)));
            z.commit = buf;
        }
    }
    if (z.format && z.bytes.size() <= 0xFFFF) {
        rp_calib_params_t calib{};
        if (rp_CalibConvertEEPROM(z.bytes.data(), static_cast<uint16_t>(z.bytes.size()), &calib) == RP_HW_CALIB_OK) {
            z.converted = true;
            z.calib = calib;
            z.broken = calib.isBroken;
            z.sets = setsOf(calib);
        }
    }
    const bool layoutFits = z.formatId && (isUniversal(*z.formatId) || *z.formatId == legacyFormatOfModel(modelId));
    z.acceptedByLibrp = z.converted && !z.broken && layoutFits;
    return z;
}

auto sameCalib(const channel_calib_t& a, const channel_calib_t& b) -> bool {
    return std::fabs(a.gainCalc - b.gainCalc) <= kGainTolerance && a.offset == b.offset;
}

auto sameFilter(const channel_filter_t& a, const channel_filter_t& b) -> bool {
    return a.aa == b.aa && a.bb == b.bb && a.pp == b.pp && a.kk == b.kk;
}

auto sameFilter(const std::optional<channel_filter_t>& a, const std::optional<channel_filter_t>& b) -> bool {
    if (!a || !b) {
        return !a && !b;
    }
    return sameFilter(*a, *b);
}

auto find(const std::vector<SetValue>& sets, const SetValue& like) -> const SetValue* {
    for (const auto& s : sets) {
        if (s.set == like.set && s.channel == like.channel) {
            return &s;
        }
    }
    return nullptr;
}

// The defaults of the model: either layout, and the filter disabled (calib -ie) counts as a default too.
auto isDefault(const SetValue& s, const Report& r) -> bool {
    const SetValue* d1 = find(r.legacyDefaults, s);
    const SetValue* d2 = find(r.universalDefaults, s);
    const bool calibDefault = (d1 != nullptr && sameCalib(s.value, d1->value)) || (d2 != nullptr && sameCalib(s.value, d2->value));
    if (!calibDefault) {
        return false;
    }
    if (!s.filter) {
        return true;
    }
    const channel_filter_t disabled{0, 0, 0, 0xffffff};
    return sameFilter(*s.filter, disabled) || (d1 != nullptr && d1->filter && sameFilter(*s.filter, *d1->filter)) ||
           (d2 != nullptr && d2->filter && sameFilter(*s.filter, *d2->filter));
}

auto aggregate(const std::vector<std::string>& sources) -> std::string {
    if (sources.empty()) {
        return "default";
    }
    bool user = false;
    bool factory = false;
    bool def = false;
    for (const auto& s : sources) {
        user = user || s == "user";
        factory = factory || s == "factory";
        def = def || s == "default";
    }
    if (user) {
        return "user";
    }
    if (factory && def) {
        return "mixed";
    }
    return factory ? "factory" : "default";
}

auto defaultFor(const Report& r, const SetValue& s) -> const SetValue* {
    // the defaults of the layout of the zone shown; the other layout if the set is missing there
    const bool universal = r.zone == "factory" ? (r.factory.formatId && isUniversal(*r.factory.formatId))
                                               : (r.user.acceptedByLibrp && r.user.formatId && isUniversal(*r.user.formatId));
    const SetValue* d = find(universal ? r.universalDefaults : r.legacyDefaults, s);
    return d != nullptr ? d : find(universal ? r.legacyDefaults : r.universalDefaults, s);
}

}  // namespace

auto formatName(int id) -> std::optional<std::string> {
    switch (id) {
        case RP_HW_PACK_ID_V1:
            return "v1_125_14";
        case RP_HW_PACK_ID_V2:
            return "v2_250_12";
        case RP_HW_PACK_ID_V3:
            return "v3_125_14_4ch";
        case RP_HW_PACK_ID_V4:
            return "v4_122_16";
        case RP_HW_PACK_ID_V5:
            return "v5_universal";
        case RP_HW_PACK_ID_V6:
            return "v6_universal_fpga";
        default:
            return std::nullopt;
    }
}

// The same grouping as calib_InitModelEx of rp-hw-calib.
auto legacyFormatOfModel(int modelId) -> int {
    switch (static_cast<rp_HPeModels_t>(modelId)) {
        case STEM_125_10_v1_0:
        case STEM_125_14_v1_0:
        case STEM_125_14_v1_1:
        case STEM_125_14_LN_v1_1:
        case STEM_125_14_LN_BO_v1_1:
        case STEM_125_14_LN_CE1_v1_1:
        case STEM_125_14_LN_CE2_v1_1:
        case STEM_125_14_Z7020_v1_0:
        case STEM_125_14_Z7020_LN_v1_1:
        case STEM_125_14_v2_0:
        case STEM_125_14_BO_v2_0:
        case STEM_125_14_Pro_v2_0:
        case STEM_125_14_Pro_BO_v2_0:
        case STEM_125_14_Z7020_Pro_v1_0:
        case STEM_125_14_Z7020_Pro_v2_0:
        case STEM_125_14_Z7020_Pro_BO_v2_0:
        case STEM_125_14_Z7020_Ind_v2_0:
        case STEM_125_14_Z7020_LL_v1_1:
        case STEM_125_14_Z7020_LL_v1_2:
        case STEM_125_14_Z7020_TI_v1_3:
        case STEM_65_16_Z7020_LL_v1_1:
        case STEM_65_16_Z7020_TI_v1_3:
            return RP_HW_PACK_ID_V1;
        case STEM_122_16SDR_v1_0:
        case STEM_122_16SDR_v1_1:
            return RP_HW_PACK_ID_V4;
        case STEM_125_14_Z7020_4IN_v1_0:
        case STEM_125_14_Z7020_4IN_v1_2:
        case STEM_125_14_Z7020_4IN_v1_3:
        case STEM_125_14_Z7020_4IN_BO_v1_3:
            return RP_HW_PACK_ID_V3;
        case STEM_250_12_v1_0:
        case STEM_250_12_v1_1:
        case STEM_250_12_v1_2:
        case STEM_250_12_v1_2a:
        case STEM_250_12_v1_2b:
        case STEM_250_12_120:
            return RP_HW_PACK_ID_V2;
        default:
            return 0;
    }
}

auto setsOf(const rp_calib_params_t& c) -> std::vector<SetValue> {
    std::vector<SetValue> sets;
    const auto add = [&](const char* name, int count, int max, const channel_calib_t* values, const channel_filter_t* filters) {
        for (int i = 0; i < count && i < max; ++i) {
            SetValue s;
            s.set = name;
            s.channel = i + 1;
            s.value = values[i];
            if (filters != nullptr) {
                s.filter = filters[i];
            }
            sets.push_back(s);
        }
    };
    add("adc_lv", c.fast_adc_count_1_1, 4, c.fast_adc_1_1, c.fast_adc_filter_1_1);
    add("adc_hv", c.fast_adc_count_1_20, 4, c.fast_adc_1_20, c.fast_adc_filter_1_20);
    add("adc_lv_ac", c.fast_adc_count_1_1_ac, 4, c.fast_adc_1_1_ac, nullptr);
    add("adc_hv_ac", c.fast_adc_count_1_20_ac, 4, c.fast_adc_1_20_ac, nullptr);
    add("dac_x1", c.fast_dac_count_x1, 2, c.fast_dac_x1, nullptr);
    add("dac_x5", c.fast_dac_count_x5, 2, c.fast_dac_x5, nullptr);
    return sets;
}

auto y2kToIso(uint32_t seconds) -> std::optional<std::string> {
    if (seconds == 0) {
        return std::nullopt;
    }
    const time_t t = static_cast<time_t>(946684800ULL + seconds);
    struct tm tm {};
    if (gmtime_r(&t, &tm) == nullptr) {
        return std::nullopt;
    }
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return std::string(buf);
}

auto boardZoneReader() -> ZoneReader {
    return [](bool factory) {
        ZoneBytes zb;
        uint8_t* data = nullptr;
        uint16_t size = 0;
        zb.code = rp_CalibGetEEPROM(&data, &size, factory);
        if (zb.code == RP_HW_CALIB_OK && data != nullptr) {
            zb.bytes.assign(data, data + size);
        }
        std::free(data);
        return zb;
    };
}

auto makeReport(const ZoneReader& reader, int modelId, std::optional<std::string> modelName, bool factoryZone) -> Report {
    Report r;
    r.model = std::move(modelName);
    r.zone = factoryZone ? "factory" : "user";
    r.user = readZone(reader, false, modelId);
    r.factory = readZone(reader, true, modelId);
    r.legacyDefaults = setsOf(rp_GetDefaultCalibrationSettings());
    r.universalDefaults = setsOf(rp_GetDefaultUniCalibrationSettings());

    const Zone& shown = factoryZone ? r.factory : r.user;
    if (!shown.readable) {
        Json d = Json::object();
        d["zone"] = shown.name;
        d["call"] = "rp_CalibGetEEPROM";
        d["calib_code"] = shown.readCode;
        rp::cli::fail(rp::cli::Exit::Hw, "The " + shown.name + " zone of the EEPROM could not be read", d,
                      "Run as root; the EEPROM is /sys/bus/i2c/devices/0-0050/eeprom");
    }
    if (factoryZone && !shown.converted) {
        Json d = Json::object();
        d["zone"] = "factory";
        d["format_id"] = shown.formatId ? Json(*shown.formatId) : Json();
        rp::cli::fail(rp::cli::Exit::Hw, "The factory zone holds no calibration this tool can read", d,
                      "The board was not calibrated at the factory, or the zone was overwritten");
    }
    const Zone& other = factoryZone ? r.user : r.factory;
    if (!other.readable) {
        r.warnings.push_back("The " + other.name + " zone of the EEPROM could not be read (code " + std::to_string(other.readCode) + ")");
    }

    // the factory zone: its own sets against the defaults
    if (r.factory.converted) {
        std::vector<std::string> fs;
        for (const auto& s : r.factory.sets) {
            fs.push_back(isDefault(s, r) ? "default" : "factory");
        }
        r.factory.source = aggregate(fs);
    }
    const std::vector<SetValue>* factorySets = r.factory.converted && !r.factory.broken ? &r.factory.sets : nullptr;
    const auto userSource = [&](const SetValue& s) -> std::string {
        if (isDefault(s, r)) {
            return "default";
        }
        const SetValue* f = factorySets != nullptr ? find(*factorySets, s) : nullptr;
        if (f != nullptr && sameCalib(s.value, f->value) && sameFilter(s.filter, f->filter)) {
            return "factory";
        }
        return "user";
    };
    if (r.user.converted) {
        std::vector<std::string> us;
        for (const auto& s : r.user.sets) {
            us.push_back(userSource(s));
        }
        r.user.source = aggregate(us);
    }

    if (factoryZone) {
        r.sets = r.factory.sets;
        for (const auto& s : r.sets) {
            r.setSources.push_back(isDefault(s, r) ? "default" : "factory");
        }
        r.inUse = false;
        if (r.factory.broken) {
            r.warnings.push_back("The factory zone misses parameters of this model");
        }
    } else if (r.user.acceptedByLibrp) {
        r.sets = r.user.sets;
        for (const auto& s : r.sets) {
            r.setSources.push_back(userSource(s));
        }
        r.inUse = true;
    } else {
        // librp applies the defaults of the model (calib_InitModelEx)
        r.sets = r.legacyDefaults;
        r.setSources.assign(r.sets.size(), "default");
        r.inUse = false;
        r.warnings.push_back("librp does not accept the user zone (" +
                             std::string(!r.user.formatId ? "unknown layout" : (r.user.broken ? "missing parameters" : "layout of another model")) +
                             "): it applies the defaults of the model");
    }
    r.source = aggregate(r.setSources);
    if (r.user.readable && r.factory.readable && !r.user.bytes.empty() && !r.factory.bytes.empty()) {
        r.sameAsFactory = r.user.bytes == r.factory.bytes;
    }
    return r;
}

namespace {

auto optJson(const std::optional<std::string>& v) -> Json {
    return v ? Json(*v) : Json();
}

auto writeText(const Report& r, std::FILE* f) -> void {
    std::fprintf(f, "Model: %s\n", r.model ? r.model->c_str() : "unknown");
    for (const Zone* z : {&r.user, &r.factory}) {
        std::fprintf(f, "Zone %-8s %s", z->name.c_str(), z->readable ? "" : "not readable");
        if (z->readable) {
            std::fprintf(f, "format %s, writes %u, source %s%s", z->format ? z->format->c_str() : "unknown", z->writeCount.value_or(0),
                         z->source ? z->source->c_str() : "-", z->broken ? ", broken" : "");
            if (z->timestamp) {
                std::fprintf(f, ", written %s", z->timestamp->c_str());
            }
        }
        std::fprintf(f, "\n");
    }
    std::fprintf(f, "Shown: %s zone, source %s, %s\n", r.zone.c_str(), r.source.c_str(), r.inUse ? "in use by librp" : "not in use by librp");
    std::fprintf(f, "%-10s %2s %10s %8s  %s\n", "set", "ch", "gain", "offset", "source");
    for (size_t i = 0; i < r.sets.size(); ++i) {
        const auto& s = r.sets[i];
        std::fprintf(f, "%-10s %2d %10.6f %8d  %s\n", s.set.c_str(), s.channel, s.value.gainCalc, s.value.offset, r.setSources[i].c_str());
    }
}

}  // namespace

auto writeReport(const Report& r, const ReportFields& f, rp::cli::Output& out) -> void {
    for (const auto& w : r.warnings) {
        out.warn(w);
    }
    if (!out.isJson()) {
        writeText(r, out.text());
        return;
    }
    out.set(f.model, optJson(r.model));
    out.set(f.zone, r.zone);
    out.set(f.source, r.source);
    out.set(f.inUse, r.inUse);
    out.set(f.sameAsFactory, r.sameAsFactory ? Json(*r.sameAsFactory) : Json());
    size_t zi = 0;
    for (const Zone* z : {&r.user, &r.factory}) {
        out.set(f.zoneName, {zi}, z->name);
        out.set(f.zoneReadable, {zi}, z->readable);
        out.set(f.zoneFormatId, {zi}, z->formatId ? Json(*z->formatId) : Json());
        out.set(f.zoneFormat, {zi}, optJson(z->format));
        out.set(f.zoneWriteCount, {zi}, z->writeCount ? Json(*z->writeCount) : Json());
        out.set(f.zoneSizeBytes, {zi}, z->bytes.empty() ? Json() : Json(static_cast<uint64_t>(z->bytes.size())));
        out.set(f.zoneTimestamp, {zi}, optJson(z->timestamp));
        out.set(f.zoneCommit, {zi}, optJson(z->commit));
        out.set(f.zoneBroken, {zi}, z->broken);
        out.set(f.zoneSource, {zi}, optJson(z->source));
        // an empty array where there are no parameters
        out.result()["zones"].element(zi)["params"] = Json::array();
        for (size_t pi = 0; pi < z->params.size(); ++pi) {
            const auto& p = z->params[pi];
            out.set(f.paramId, {zi, pi}, p.id ? Json(*p.id) : Json());
            out.set(f.paramName, {zi, pi}, p.name);
            out.set(f.paramValue, {zi, pi}, p.value);
        }
        ++zi;
    }
    out.result()["sets"] = Json::array();
    for (size_t i = 0; i < r.sets.size(); ++i) {
        const auto& s = r.sets[i];
        out.set(f.setName, {i}, s.set);
        out.set(f.setChannel, {i}, s.channel);
        out.set(f.setGain, {i}, s.value.gainCalc);
        out.set(f.setOffset, {i}, s.value.offset);
        out.set(f.setBaseScaleV, {i}, rp::cli::floatToDouble(s.value.baseScale));
        out.set(f.setCalibValue, {i}, s.value.calibValue);
        out.set(f.setFilterAa, {i}, s.filter ? Json(s.filter->aa) : Json());
        out.set(f.setFilterBb, {i}, s.filter ? Json(s.filter->bb) : Json());
        out.set(f.setFilterPp, {i}, s.filter ? Json(s.filter->pp) : Json());
        out.set(f.setFilterKk, {i}, s.filter ? Json(s.filter->kk) : Json());
        out.set(f.setSource, {i}, r.setSources[i]);
        const SetValue* fs = r.factory.converted ? find(r.factory.sets, s) : nullptr;
        out.set(f.setFactoryGain, {i}, fs != nullptr ? Json(fs->value.gainCalc) : Json());
        out.set(f.setFactoryOffset, {i}, fs != nullptr ? Json(fs->value.offset) : Json());
        const SetValue* d = defaultFor(r, s);
        out.set(f.setDefaultGain, {i}, d != nullptr ? d->value.gainCalc : 1.0);
        out.set(f.setDefaultOffset, {i}, d != nullptr ? d->value.offset : 0);
    }
}

}  // namespace calibtool
