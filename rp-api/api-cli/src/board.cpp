/**
 * @brief The board context: ranges, choices and features from the facts of a model.
 *
 * Nothing here reads the board; board_load.cpp does (hw-profiles, version files).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/board.h"

#include <cmath>
#include <fstream>

#include "rp-cli/parse.h"
#include "rp-cli/version.h"

namespace rp::cli::board {

namespace {

// The enum rp_HPeModels_t of rp_hw-profiles.h in order; test_board compares it.
constexpr const char* kModelNames[] = {
    "STEM_125_10_v1_0",
    "STEM_125_14_v1_0",
    "STEM_125_14_v1_1",
    "STEM_122_16SDR_v1_0",
    "STEM_122_16SDR_v1_1",
    "STEM_125_14_LN_v1_1",
    "STEM_125_14_Z7020_v1_0",
    "STEM_125_14_Z7020_LN_v1_1",
    "STEM_125_14_Z7020_4IN_v1_0",
    "STEM_125_14_Z7020_4IN_v1_2",
    "STEM_125_14_Z7020_4IN_v1_3",
    "STEM_250_12_v1_0",
    "STEM_250_12_v1_1",
    "STEM_250_12_v1_2",
    "STEM_250_12_120",
    "STEM_250_12_v1_2a",
    "STEM_250_12_v1_2b",
    "STEM_125_14_LN_BO_v1_1",
    "STEM_125_14_LN_CE1_v1_1",
    "STEM_125_14_LN_CE2_v1_1",
    "STEM_125_14_v2_0",
    "STEM_125_14_Pro_v2_0",
    "STEM_125_14_Z7020_Pro_v2_0",
    "STEM_125_14_Z7020_Ind_v2_0",
    "STEM_125_14_Z7020_Pro_v1_0",
    "STEM_125_14_Z7020_LL_v1_1",
    "STEM_65_16_Z7020_LL_v1_1",
    "STEM_125_14_Z7020_LL_v1_2",
    "STEM_125_14_Z7020_TI_v1_3",
    "STEM_65_16_Z7020_TI_v1_3",
    "STEM_125_14_Z7020_4IN_BO_v1_3",
    "STEM_125_14_BO_v2_0",
    "STEM_125_14_Pro_BO_v2_0",
    "STEM_125_14_Z7020_Pro_BO_v2_0",
};

auto numbered(int first, int count) -> std::vector<std::string> {
    std::vector<std::string> list;
    for (int i = 0; i < count; ++i) {
        list.push_back(std::to_string(first + i));
    }
    return list;
}

// 1-based channel within the model, else E_PARAM (a mistake of the caller, not of the user: the
// channel option has the choices of the model).
auto channelIndex(int ch, int count, const char* what) -> size_t {
    if (ch < 1 || ch > count || ch > kMaxChannels) {
        Json d = Json::object();
        d["channel"] = ch;
        d["channels"] = count;
        fail(Exit::Param, std::string("No ") + what + " channel " + std::to_string(ch) + " on this board model", d);
    }
    return static_cast<size_t>(ch - 1);
}

// The limit of the generator output: librp multiplies the amplitude and the offset by 2 into
// 50 Ohm and compares the sum with the out full scale.
auto genLimit(const BoardFacts& f, int ch, bool load50Ohm) -> std::optional<double> {
    if (!f.dacPresent) {
        return std::nullopt;
    }
    const size_t i = channelIndex(ch, f.dacChannels, "fast DAC");
    const double fs = floatToDouble(f.dacOutFullScaleV[i]);
    return load50Ohm ? fs / 2.0 : fs;
}

auto trimmed(std::string s) -> std::string {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

auto orNull(const std::optional<std::string>& v) -> Json {
    return v ? Json(*v) : Json();
}

}  // namespace

// --- Context ---------------------------------------------------------------------------------

auto Context::fromFacts(BoardFacts facts) -> Context {
    Context c;
    c.m_facts = std::make_shared<const BoardFacts>(std::move(facts));
    return c;
}

auto Context::unavailable(Error reason) -> Context {
    Context c;
    c.m_problem = std::make_shared<const Error>(std::move(reason));
    return c;
}

auto Context::facts() const -> const BoardFacts& {
    if (m_facts == nullptr) {
        throw CliError(m_problem != nullptr ? *m_problem : Error{Exit::Hw, "The board model is not known", {}, Json::object()});
    }
    return *m_facts;
}

auto Context::model() const -> BoardModel {
    const BoardFacts& f = facts();
    return BoardModel{f.modelId, f.modelName};
}

auto modelEnumName(int id) -> std::string {
    constexpr int count = static_cast<int>(sizeof(kModelNames) / sizeof(kModelNames[0]));
    return id >= 0 && id < count ? kModelNames[id] : "";
}

auto modelIds() -> std::vector<int> {
    std::vector<int> ids;
    for (int id = 0; id < static_cast<int>(sizeof(kModelNames) / sizeof(kModelNames[0])); ++id) {
        ids.push_back(id);
    }
    return ids;
}

auto factsJson(const BoardFacts& f) -> Json {
    const auto floats = [](const std::array<float, kMaxChannels>& values, uint8_t count) {
        Json list = Json::array();
        for (size_t i = 0; i < count && i < values.size(); ++i) {
            list.pushBack(floatToDouble(values[i]));
        }
        return list;
    };
    const auto bools = [](const std::array<bool, kMaxChannels>& values, uint8_t count) {
        Json list = Json::array();
        for (size_t i = 0; i < count && i < values.size(); ++i) {
            list.pushBack(values[i]);
        }
        return list;
    };
    Json j = Json::object();
    j["model_id"] = f.modelId;
    j["model_enum"] = modelEnumName(f.modelId);
    j["model_name"] = f.modelName;
    j["base_rate_hz"] = f.baseRateHz;
    j["adc_rate_hz"] = f.adcRateHz;
    j["adc_channels"] = f.adcChannels;
    j["adc_bits"] = f.adcBits;
    j["adc_full_scale_v"] = floatToDouble(f.adcFullScaleV);
    j["adc_gain_lv"] = floats(f.adcGainLv, f.adcChannels);
    j["adc_gain_hv"] = floats(f.adcGainHv, f.adcChannels);
    j["adc_lv_hv"] = f.adcLvHv;
    j["adc_ac_dc"] = f.adcAcDc;
    j["adc_split_trigger"] = f.adcSplitTrigger;
    j["adc_16bit_mode"] = f.adc16BitMode;
    j["dac_present"] = f.dacPresent;
    j["dac_rate_hz"] = f.dacRateHz;
    j["dac_channels"] = f.dacChannels;
    j["dac_out_full_scale_v"] = floats(f.dacOutFullScaleV, f.dacChannels);
    j["dac_gain_x5"] = f.dacGainX5;
    j["dac_load_50ohm"] = f.dacLoad50Ohm;
    j["gen_min_hz"] = f.genMinHz;
    j["gen_max_hz"] = f.genMaxHz;
    j["spectrum_max_hz"] = f.spectrumMaxHz;
    j["ext_trigger_level"] = f.extTriggerLevel;
    j["ext_trigger_full_scale_v"] = floatToDouble(f.extTriggerFullScaleV);
    j["ext_trigger_signed"] = f.extTriggerSigned;
    j["slow_adc_channels"] = f.slowAdcChannels;
    j["slow_adc_full_scale_v"] = floats(f.slowAdcFullScaleV, f.slowAdcChannels);
    j["slow_dac_channels"] = f.slowDacChannels;
    j["slow_dac_full_scale_v"] = floats(f.slowDacFullScaleV, f.slowDacChannels);
    j["slow_dac_signed"] = bools(f.slowDacSigned, f.slowDacChannels);
    j["gpio_p"] = f.gpioP;
    j["gpio_n"] = f.gpioN;
    j["daisy_clock"] = f.daisyClock;
    j["pll_control"] = f.pllControl;
    j["e3"] = f.e3;
    j["e3_high_speed_gpio"] = f.e3HighSpeedGpio;
    j["e3_qspi_emmc"] = f.e3QspiEmmc;
    j["x_streaming"] = f.xStreaming;
    j["calib_in_fpga"] = f.calibInFpga;
    return j;
}

auto applyModel(ToolSpec& spec, const Context& ctx) -> void {
    if (ctx.available()) {
        spec.boardModel(ctx.model());
    } else {
        spec.boardModelUnknown(ctx.problem() != nullptr ? ctx.problem()->message : std::string());
    }
}

// --- versions --------------------------------------------------------------------------------

auto versionsFrom(const std::string& versionTxt, const std::string& osVersionFile) -> Versions {
    Versions v;
    v.tool = std::string(buildVersion()) + "-" + buildRevision();
    // "# Version: 3.00-0000" and "# Build: 919" of the ecosystem zip (Makefile.x86, GREET_MSG)
    if (std::ifstream in(versionTxt); in) {
        std::string line;
        while (std::getline(in, line)) {
            const auto take = [&](const char* key, std::optional<std::string>& to) {
                const auto at = line.find(key);
                if (at != std::string::npos && !to) {
                    const std::string value = trimmed(line.substr(at + std::string(key).size()));
                    if (!value.empty()) {
                        to = value;
                    }
                }
            };
            take("Version:", v.ecosystem);
            take("Build:", v.ecosystemBuild);
        }
    }
    // the ubuntu image writes its version to /root/.version (stages/10-rootfs.sh)
    if (std::ifstream in(osVersionFile); in) {
        std::string line;
        std::getline(in, line);
        if (line = trimmed(line); !line.empty()) {
            v.os = line;
        }
    }
    return v;
}

auto versionsJson(const Versions& v) -> Json {
    Json j = Json::object();
    j["tool"] = v.tool;
    j["ecosystem"] = orNull(v.ecosystem);
    j["ecosystem_build"] = orNull(v.ecosystemBuild);
    j["os"] = orNull(v.os);
    j["fpga"] = orNull(v.fpga);
    j["dts"] = orNull(v.dts);
    return j;
}

// --- ranges and choices ----------------------------------------------------------------------

auto adcChannels(const Context& ctx) -> std::vector<std::string> {
    return numbered(1, ctx.available() ? ctx.facts().adcChannels : kMaxChannels);
}

auto dacChannels(const Context& ctx) -> std::vector<std::string> {
    if (!ctx.available()) {
        return numbered(1, 2);
    }
    const BoardFacts& f = ctx.facts();
    return f.dacPresent ? numbered(1, f.dacChannels) : std::vector<std::string>{};
}

auto genFrequency(const Context& ctx) -> std::optional<Range> {
    if (!ctx.available() || !ctx.facts().dacPresent) {
        return std::nullopt;
    }
    return Range{0, ctx.facts().dacRateHz / 2.0};
}

auto genAmplitude(const Context& ctx, int ch, bool load50Ohm) -> std::optional<Range> {
    if (!ctx.available()) {
        return std::nullopt;
    }
    const auto limit = genLimit(ctx.facts(), ch, load50Ohm);
    return limit ? std::optional<Range>(Range{0, *limit}) : std::nullopt;
}

auto genOffset(const Context& ctx, int ch, bool load50Ohm) -> std::optional<Range> {
    if (!ctx.available()) {
        return std::nullopt;
    }
    const auto limit = genLimit(ctx.facts(), ch, load50Ohm);
    return limit ? std::optional<Range>(Range{-*limit, *limit}) : std::nullopt;
}

auto requireAmplitudeAndOffset(const Context& ctx, int ch, double amplitude, double offset, bool load50Ohm) -> void {
    if (!ctx.available() || !ctx.facts().dacPresent) {
        return;
    }
    const BoardFacts& f = ctx.facts();
    const size_t i = channelIndex(ch, f.dacChannels, "fast DAC");
    // as librp: floats, both values doubled into 50 Ohm (gen_setAmplitudeCheck), the sum and the full
    // scale compared in units of 1e-5 V, truncated (gen_checkAmplitudeAndOffset)
    const float koff = load50Ohm ? 2.0f : 1.0f;
    const float a = static_cast<float>(amplitude) * koff;
    const float o = static_cast<float>(offset) * koff;
    const float fs = f.dacOutFullScaleV[i];
    const auto units = [](float v) { return static_cast<long long>(v * 100000); };
    if (units(std::fabs(a) + std::fabs(o)) > units(fs)) {
        const double limit = load50Ohm ? floatToDouble(fs) / 2.0 : floatToDouble(fs);
        std::string why = "(|amplitude| + |offset| = " + valueToString(std::fabs(amplitude) + std::fabs(offset)) + " V exceeds " + valueToString(limit) + " V";
        why += load50Ohm ? " into 50 Ohm)" : ")";
        Json d = Json::object();
        d["option"] = "amplitude";
        d["amplitude"] = amplitude;
        d["offset"] = offset;
        d["limit"] = limit;
        d["channel"] = ch;
        fail(Exit::Range, "Amplitude and offset of channel " + std::to_string(ch) + " are out of range " + why, d);
    }
}

auto adcInputRange(const Context& ctx, int ch, bool hv) -> std::optional<Range> {
    if (!ctx.available()) {
        return std::nullopt;
    }
    const BoardFacts& f = ctx.facts();
    const size_t i = channelIndex(ch, f.adcChannels, "fast ADC");
    const float gain = hv ? f.adcGainHv[i] : f.adcGainLv[i];
    if (gain <= 0 || (hv && !f.adcLvHv)) {
        return std::nullopt;
    }
    const double v = floatToDouble(f.adcFullScaleV) * floatToDouble(gain);
    return Range{-v, v};
}

auto extTriggerLevel(const Context& ctx) -> std::optional<Range> {
    if (!ctx.available() || !ctx.facts().extTriggerLevel) {
        return std::nullopt;
    }
    const double fs = floatToDouble(ctx.facts().extTriggerFullScaleV);
    return Range{ctx.facts().extTriggerSigned ? -fs : 0.0, fs};
}

auto decimationRange() -> Range {
    return Range{1, 65536};
}

auto isDecimation(uint64_t value) -> bool {
    return value == 1 || value == 2 || value == 4 || value == 8 || (value >= 16 && value <= 65536);
}

auto requireDecimation(uint64_t value, std::string_view option) -> void {
    if (!isDecimation(value)) {
        Json d = Json::object();
        d["option"] = std::string(option);
        d["value"] = std::to_string(value);
        d["range"]["min"] = 1;
        d["range"]["max"] = 65536;
        fail(Exit::Range, "Decimation " + std::to_string(value) + " is not one of 1, 2, 4, 8, 16..65536", d);
    }
}

auto acqBufferSize() -> Range {
    return Range{1, static_cast<double>(kAdcBufferSamples)};
}

auto gpioPins(const Context& ctx) -> std::vector<std::string> {
    constexpr int kEnumPins = 11;  // RP_DIO0_P..RP_DIO10_P of rp_enums.h
    const int p = ctx.available() ? ctx.facts().gpioP : kEnumPins;
    const int n = ctx.available() ? ctx.facts().gpioN : kEnumPins;
    std::vector<std::string> pins;
    for (int i = 0; i < p; ++i) {
        pins.push_back("DIO" + std::to_string(i) + "_P");
    }
    for (int i = 0; i < n; ++i) {
        pins.push_back("DIO" + std::to_string(i) + "_N");
    }
    return pins;
}

auto slowAdcChannels(const Context& ctx) -> std::vector<std::string> {
    return numbered(0, ctx.available() ? ctx.facts().slowAdcChannels : kMaxChannels);
}

auto slowDacChannels(const Context& ctx) -> std::vector<std::string> {
    return numbered(0, ctx.available() ? ctx.facts().slowDacChannels : kMaxChannels);
}

auto slowDacRange(const Context& ctx, int ch) -> std::optional<Range> {
    if (!ctx.available()) {
        return std::nullopt;
    }
    const BoardFacts& f = ctx.facts();
    if (ch < 0 || ch >= f.slowDacChannels || ch >= kMaxChannels) {
        Json d = Json::object();
        d["channel"] = ch;
        d["channels"] = f.slowDacChannels;
        fail(Exit::Param, "No slow DAC output " + std::to_string(ch) + " on this board model", d);
    }
    const auto i = static_cast<size_t>(ch);
    const double fs = floatToDouble(f.slowDacFullScaleV[i]);
    return Range{f.slowDacSigned[i] ? -fs : 0.0, fs};
}

// --- features --------------------------------------------------------------------------------

auto featureName(Feature f) -> const char* {
    switch (f) {
        case Feature::Dac:
            return "dac";
        case Feature::DacGainX5:
            return "dac_gain_x5";
        case Feature::DacLoad50Ohm:
            return "dac_load_50ohm";
        case Feature::AdcAcDc:
            return "adc_ac_dc";
        case Feature::AdcLvHv:
            return "adc_lv_hv";
        case Feature::SplitTrigger:
            return "split_trigger";
        case Feature::ExtTriggerLevel:
            return "ext_trigger_level";
        case Feature::DaisyClock:
            return "daisy_clock";
        case Feature::PllControl:
            return "pll_control";
        case Feature::E3:
            return "e3";
        case Feature::E3HighSpeedGpio:
            return "e3_high_speed_gpio";
        case Feature::Adc16Bit:
            return "adc_16bit";
        case Feature::XStreaming:
            return "x_streaming";
    }
    return "unknown";
}

auto hasFeature(const Context& ctx, Feature f) -> bool {
    if (!ctx.available()) {
        return false;
    }
    const BoardFacts& b = ctx.facts();
    switch (f) {
        case Feature::Dac:
            return b.dacPresent;
        case Feature::DacGainX5:
            return b.dacGainX5;
        case Feature::DacLoad50Ohm:
            return b.dacLoad50Ohm;
        case Feature::AdcAcDc:
            return b.adcAcDc;
        case Feature::AdcLvHv:
            return b.adcLvHv;
        case Feature::SplitTrigger:
            return b.adcSplitTrigger;
        case Feature::ExtTriggerLevel:
            return b.extTriggerLevel;
        case Feature::DaisyClock:
            return b.daisyClock;
        case Feature::PllControl:
            return b.pllControl;
        case Feature::E3:
            return b.e3;
        case Feature::E3HighSpeedGpio:
            return b.e3HighSpeedGpio;
        case Feature::Adc16Bit:
            return b.adc16BitMode;
        case Feature::XStreaming:
            return b.xStreaming;
    }
    return false;
}

auto requireFeature(const Context& ctx, Feature f) -> void {
    const BoardFacts& b = ctx.facts();  // E_HW if not known
    if (!hasFeature(ctx, f)) {
        Json d = Json::object();
        d["feature"] = featureName(f);
        d["model"] = b.modelName;
        d["model_id"] = b.modelId;
        fail(Exit::Unsupported, b.modelName + " has no '" + featureName(f) + "'", d);
    }
}

}  // namespace rp::cli::board
