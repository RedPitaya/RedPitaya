/**
 * @brief The board context of the console tools (rp-cli-board): the model and its facts, versions,
 * ranges and choices of options by model, features.
 *
 * Only the hardware profiles are read (rp_HPGet*), never the FPGA: --help and --describe do not
 * depend on the loaded bitstream. The first read of a board takes the EEPROM (~0.2 s), later ones the
 * cache of hw-profiles (/var/run/rp_hw_profile.cache).
 *
 *   const auto ctx = rp::cli::board::Context::fromBoard();
 *   ToolSpec spec("generate", "...");
 *   rp::cli::board::applyModel(spec, ctx);
 *   spec.option("freq").type(Type::Float).unit("Hz").range(rp::cli::board::genFrequency(ctx));
 *
 * A range function returns nullopt when the model is not known: the option is then not checked by
 * the parser (librp still checks it). A choices function returns the widest list then.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_BOARD_H
#define RP_CLI_BOARD_H

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rp-cli/error.h"
#include "rp-cli/spec.h"

namespace rp::cli::board {

inline constexpr int kMaxChannels = 4;

// What the hardware profile says about a model; the units are in the names.
struct BoardFacts {
    int modelId = -1;
    std::string modelName;  // "STEMlab 125-14 v1.1"

    uint32_t baseRateHz = 0;  // the FPGA clock (rp_HPGetBaseSpeedHz): the logic analyzer samples at it
    uint32_t adcRateHz = 0;
    uint8_t adcChannels = 0;
    uint8_t adcBits = 0;
    float adcFullScaleV = 0;                              // of the ADC chip (HWADCFullScale)
    std::array<float, kMaxChannels> adcGainLv{};          // input divider, LV (RP_HP_ADC_GAIN_NORMAL)
    std::array<float, kMaxChannels> adcGainHv{};          // HV (RP_HP_ADC_GAIN_HIGH); 0: no HV mode
    bool adcLvHv = false;
    bool adcAcDc = false;
    bool adcSplitTrigger = false;
    bool adc16BitMode = false;

    bool dacPresent = false;
    uint32_t dacRateHz = 0;
    uint8_t dacChannels = 0;
    std::array<float, kMaxChannels> dacOutFullScaleV{};  // without the x5 gain of 250-12
    bool dacGainX5 = false;
    bool dacLoad50Ohm = false;
    uint32_t genMinHz = 0;  // the frequency range the applications offer (not a limit of librp)
    uint32_t genMaxHz = 0;
    uint32_t spectrumMaxHz = 0;  // the highest frequency of the spectrum analyzer (rp_HPGetSpectrumFastADCSpeedHz)

    bool extTriggerLevel = false;
    float extTriggerFullScaleV = 0;
    bool extTriggerSigned = false;

    uint8_t slowAdcChannels = 0;
    std::array<float, kMaxChannels> slowAdcFullScaleV{};
    uint8_t slowDacChannels = 0;
    std::array<float, kMaxChannels> slowDacFullScaleV{};
    std::array<bool, kMaxChannels> slowDacSigned{};

    uint8_t gpioP = 0;  // DIO0_P..DIO{gpioP-1}_P
    uint8_t gpioN = 0;

    bool daisyClock = false;
    bool pllControl = false;
    bool e3 = false;
    bool e3HighSpeedGpio = false;
    bool e3QspiEmmc = false;
    bool xStreaming = false;
    bool calibInFpga = false;
};

// The board a tool runs on, or a model given without a board (tests, golden files).
// Cheap to copy: the facts are shared.
class Context {
   public:
    // Reads the hardware profile of this board now. Never throws: a failure makes an unavailable
    // context that keeps the reason (--help and --describe still work).
    static auto fromBoard() -> Context;
    // The profile of model `id` without a board (rp_HPSetModelOverride, cleared again before it
    // returns): golden files, --describe of every model. Unknown id: an unavailable context (E_PARAM).
    static auto forModel(int id) -> Context;
    static auto fromFacts(BoardFacts facts) -> Context;
    static auto unavailable(Error reason) -> Context;

    auto available() const -> bool { return m_facts != nullptr; }
    // E_HW with the reason if the model could not be read.
    auto facts() const -> const BoardFacts&;
    auto model() const -> BoardModel;  // E_HW as facts()
    // Why the context is unavailable; nullptr if it is available.
    auto problem() const -> const Error* { return m_problem.get(); }

   private:
    Context() = default;  // through the factories only
    std::shared_ptr<const BoardFacts> m_facts;
    std::shared_ptr<const Error> m_problem;
};

// The name of the model in the enum of hw-profiles ("STEM_125_14_v1_1"); "" for an unknown id.
auto modelEnumName(int id) -> std::string;
// Every model id of hw-profiles: 0 .. STEM_MODEL_COUNT - 1.
auto modelIds() -> std::vector<int>;

// The facts as JSON, keys in snake_case with the unit as suffix ("adc_rate_hz"); floats in their
// short form. The golden file of all models (tools/golden) and later rp_board_info use it.
auto factsJson(const BoardFacts& f) -> Json;

// Tells the table which model its ranges are for, or that the model is not known.
auto applyModel(ToolSpec& spec, const Context& ctx) -> void;

// --- versions --------------------------------------------------------------------------------

struct Versions {
    std::string tool;                            // VERSION-REVISION of the ecosystem build of the tool
    std::optional<std::string> ecosystem;        // "Version:" of /opt/redpitaya/version.txt
    std::optional<std::string> ecosystemBuild;   // "Build:" of /opt/redpitaya/version.txt
    std::optional<std::string> os;               // first line of /root/.version (ubuntu image)
    std::optional<std::string> fpga;             // rp_HPGetFPGAVersion: "z10_125"
    std::optional<std::string> dts;              // rp_HPGetDTSVersion
};

// Missing files or getters give nullopt, never an error.
auto versions() -> Versions;
// The same from other files (tests).
auto versionsFrom(const std::string& versionTxt, const std::string& osVersionFile) -> Versions;
// {"tool":..., "ecosystem":..., "ecosystem_build":..., "os":..., "fpga":..., "dts":...}, null for missing.
auto versionsJson(const Versions& v) -> Json;

// --- ranges and choices ----------------------------------------------------------------------
// Each one follows the check librp makes, so that the parser rejects what librp would reject and
// nothing that librp accepts.

// Fast ADC channels: "1", "2" (, "3", "4"). Unknown model: 1..4.
auto adcChannels(const Context& ctx) -> std::vector<std::string>;
// Fast DAC channels: "1", "2"; empty without a DAC. Unknown model: 1..2.
auto dacChannels(const Context& ctx) -> std::vector<std::string>;
// Generator frequency, Hz: [0, DAC rate / 2] (gen_setFrequency).
auto genFrequency(const Context& ctx) -> std::optional<Range>;
// Generator amplitude of channel `ch` (1-based) as librp takes it (rp_GenAmp: peak, V; the old
// `generate` tool takes Vpp, twice as much): [0, out full scale], halved into 50 Ohm
// (gen_setAmplitudeCheck). librp takes |amplitude|, the range has no negative values as the old
// tool. librp checks |amplitude| + |offset| against the same limit: requireAmplitudeAndOffset().
auto genAmplitude(const Context& ctx, int ch, bool load50Ohm = false) -> std::optional<Range>;
// Generator offset of channel `ch`, V: [-limit, limit] as for the amplitude.
auto genOffset(const Context& ctx, int ch, bool load50Ohm = false) -> std::optional<Range>;
// |amplitude| + |offset| within the limit of the channel, else E_RANGE (option "amplitude"):
// the same float arithmetic as gen_checkAmplitudeAndOffset. No check for an unknown model.
auto requireAmplitudeAndOffset(const Context& ctx, int ch, double amplitude, double offset, bool load50Ohm = false) -> void;
// Input range of ADC channel `ch`, V: +-(ADC full scale * divider) for LV or HV. librp clamps a
// trigger level beyond it; a tool may reject it instead. nullopt also for HV on a model without HV.
auto adcInputRange(const Context& ctx, int ch, bool hv = false) -> std::optional<Range>;
// External trigger level, V; nullopt if the model has no level for it.
auto extTriggerLevel(const Context& ctx) -> std::optional<Range>;
// Decimation: 1, 2, 4, 8 or 16..65536 (acq_SetDecimationFactor). The range for the table,
// isDecimation() for the gaps; requireDecimation() gives E_RANGE (option "decimation").
auto decimationRange() -> Range;
auto isDecimation(uint64_t value) -> bool;
auto requireDecimation(uint64_t value, std::string_view option = "decimation") -> void;
// Samples in the acquisition buffer of librp (ADC_BUFFER_SIZE, the same on every model).
inline constexpr uint32_t kAdcBufferSamples = 16 * 1024;
auto acqBufferSize() -> Range;
// GPIO pins: DIO0_P..DIO{n}_P, DIO0_N..DIO{n}_N. Unknown model: up to DIO10 (librp's enum).
auto gpioPins(const Context& ctx) -> std::vector<std::string>;
// Slow ADC inputs "0".."3" (AIN), slow DAC outputs "0".."3" (AOUT). Unknown model: 0..3.
auto slowAdcChannels(const Context& ctx) -> std::vector<std::string>;
auto slowDacChannels(const Context& ctx) -> std::vector<std::string>;
// Slow DAC output of channel `ch` (0-based), V: [0, full scale] ([-fs, fs] if signed). librp
// clamps a value beyond it (cmn_convertToCnt); a tool may reject it instead.
auto slowDacRange(const Context& ctx, int ch) -> std::optional<Range>;

// --- features --------------------------------------------------------------------------------

enum class Feature { Dac, DacGainX5, DacLoad50Ohm, AdcAcDc, AdcLvHv, SplitTrigger, ExtTriggerLevel, DaisyClock, PllControl, E3, E3HighSpeedGpio, Adc16Bit, XStreaming };

auto featureName(Feature f) -> const char*;  // "dac", "dac_gain_x5", ...
// false for an unknown model.
auto hasFeature(const Context& ctx, Feature f) -> bool;
// E_UNSUPPORTED naming the model if it has no such feature; E_HW if the model is not known.
auto requireFeature(const Context& ctx, Feature f) -> void;

}  // namespace rp::cli::board

#endif  // RP_CLI_BOARD_H
