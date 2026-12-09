/**
 * @brief The option table of the named form of bode.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "bode_spec.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bodetool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;
namespace files = rp::cli::files;

auto isNamedForm(int argc, char** argv) -> bool {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strncmp(argv[i], "--", 2) == 0) {
            return true;
        }
    }
    return false;
}

auto sweepRange(const board::Context& ctx) -> std::optional<Range> {
    if (!ctx.available() || !ctx.facts().dacPresent || ctx.facts().adcRateHz == 0) {
        return std::nullopt;
    }
    const auto& f = ctx.facts();
    const double rate = static_cast<double>(f.adcRateHz);
    // kPeriods periods at decimation 65536 in the buffer of 16384 samples
    const double fit = std::ceil(kPeriods * rate / (65536.0 * board::kAdcBufferSamples));
    const double min = std::max({1.0, fit, static_cast<double>(f.genMinHz)});
    double max = rate / 2;
    if (f.dacRateHz > 0) {
        max = std::min(max, f.dacRateHz / 2.0);
    }
    return Range{min, max};
}

auto sweepFrequencies(double start, double stop, unsigned steps, bool log) -> std::vector<float> {
    // the arithmetic of the old tool: log10f of the limits, a double step, pow into a float
    std::vector<float> v;
    if (steps < 2) {
        return v;
    }
    double a = 0;
    double c = 0;
    float step = 0;
    if (log) {
        const double b = log10f(static_cast<float>(stop));
        a = log10f(static_cast<float>(start));
        c = (b - a) / (steps - 1);
    } else {
        step = (static_cast<float>(stop) - static_cast<float>(start)) / static_cast<float>(steps - 1);
    }
    const float first = static_cast<float>(start);
    for (unsigned i = 0; i < steps; ++i) {
        if (log) {
            v.push_back(static_cast<float>(std::pow(10.f, c * static_cast<int>(i) + a)));
        } else {
            v.push_back(first + step * static_cast<float>(i));
        }
    }
    return v;
}

auto makeBode(const board::Context& ctx) -> Bode {
    Bode b{ToolSpec("bode", "Bode analyzer: sweep a sine over a frequency range on output 1, return the gain and phase of IN2 against IN1."), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = b.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("bode --start-freq FREQ --stop-freq FREQ [OPTIONS]\n       bode CHANNEL AMPLITUDE DC_BIAS AVERAGING STEPS START_FREQ STOP_FREQ SCALE PROBE\n       bode -calib");
    spec.description(
        "Output 1 drives the device under test: IN1 is connected to its input, IN2 to its output. For every frequency of the "
        "sweep the generator gives a sine, the inputs capture 8 of its periods, the gain (IN2/IN1, dB) and the phase "
        "(IN2 - IN1, deg) are measured; the output is off between the points and afterwards. The correction of the "
        "calibration file /tmp/ba_calib.data (bode -calib or --calibrate) is subtracted. "
        "The positional form of the old tool works as before, by the old code; an argument that starts with -- selects the "
        "named form. The named form ends with E_BUSY while a web application, a server, another tool on the fast ADC or DAC "
        "or another lease holds the board.");

    const auto range = sweepRange(ctx);
    if (board::dacChannels(ctx).empty()) {
        spec.description(spec.descriptionText() + " This board model has no outputs: every call ends with E_UNSUPPORTED.");
    }

    const auto o = [&](const char* name, const char* group) -> rp::cli::OptionSpec& { return spec.option(name).group(group); };
    o("start_freq", "Sweep").alias("--start-freq").type(Type::Float).unit("Hz").range(range).required().help("Lower frequency of the sweep");
    o("stop_freq", "Sweep").alias("--stop-freq").type(Type::Float).unit("Hz").range(range).required().help("Upper frequency of the sweep (not below the lower one)");
    o("steps", "Sweep").type(Type::UInt).range({2, 10000}).def(uint64_t(50)).help("Points of the sweep, both limits included");
    o("scale", "Sweep").type(Type::Enum).choices({"log", "lin"}).def(std::string("log")).help("Spacing of the points: logarithmic or linear");
    o("averaging", "Sweep").type(Type::UInt).range({1, 10000}).def(uint64_t(1)).help("Measurements per point; their gains in dB are averaged, the phase is the one of the last");
    o("amplitude", "Stimulus").type(Type::Float).unit("V").range(board::genAmplitude(ctx, 1)).def(0.5).help("Peak amplitude of the sine on output 1 (1 V: 2 Vpp)");
    o("offset", "Stimulus").alias("--dc-bias").type(Type::Float).unit("V").range(board::genOffset(ctx, 1)).def(0.0).help("DC bias of the sine; |amplitude| + |offset| within the output range");
    o("probe", "Inputs").type(Type::UInt).range({1, 1000}).def(uint64_t(1)).help("Attenuation of the probes on both inputs (1 or 10 ...)");
    o("calibration", "Calibration").type(Type::Bool).def(true).help("Subtract the correction of /tmp/ba_calib.data (if there is one)");
    o("calibrate", "Calibration")
        .kind(Kind::Configure)
        .conflictsWith("calibration")
        .help("Calibration sweep: OUT1 to IN1 and IN2 directly; the raw response replaces /tmp/ba_calib.data at the end (as bode -calib)");
    b.out = files::addOutputOptions(spec, {files::Format::Csv});

    const auto st = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("stimulus.") + name, type, help); };
    b.channel = st("channel", FieldType::UInt, "The output of the stimulus (always 1)");
    b.amplitudeV = st("amplitude_v", FieldType::Float, "Peak amplitude").unit("V");
    b.offsetV = st("offset_v", FieldType::Float, "DC bias").unit("V");
    const auto sw = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("sweep.") + name, type, help); };
    b.startHz = sw("start_hz", FieldType::Float, "Lower frequency").unit("Hz");
    b.stopHz = sw("stop_hz", FieldType::Float, "Upper frequency").unit("Hz");
    b.steps = sw("steps", FieldType::UInt, "Points asked for");
    b.scale = sw("scale", FieldType::String, "log or lin");
    b.averaging = sw("averaging", FieldType::UInt, "Measurements per point");
    b.probe = sw("probe", FieldType::UInt, "Attenuation of the probes");
    b.periods = sw("periods", FieldType::UInt, "Periods of the stimulus per capture");
    b.calibration = sw("calibration", FieldType::String,
                       "used (the correction of /tmp/ba_calib.data subtracted), missing (no file), off (--no-calibration), written (--calibrate)");
    b.skipped = sw("skipped_points", FieldType::UInt, "Points left out: no measurement of theirs gave a number (no signal on an input)");
    const auto pt = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("points[].") + name, type, help); };
    b.frequencyHz = pt("frequency_hz", FieldType::Float, "Frequency of the point").unit("Hz");
    b.gainDb = pt("gain_db", FieldType::Float, "Gain IN2/IN1 (corrected unless --calibrate); null if not a number").unit("dB").nullable();
    b.phaseDeg = pt("phase_deg", FieldType::Float, "Phase IN2 - IN1 (corrected unless --calibrate); null if not a number").unit("deg").nullable();

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported, rp::cli::Exit::Interrupted});
    if (!board::dacChannels(ctx).empty()) {
        // frequencies within the range of the model (the 122-16 starts at 300 kHz)
        const bool high = range && range->min > 100;
        const std::string lo = high ? "1M" : "1k";
        const std::string hi = high ? "30M" : "1M";
        spec.example({"--start-freq " + lo + " --stop-freq " + hi + " --steps 20 --json", "20 points from " + lo + "Hz to " + hi + "Hz, logarithmic", true});
        spec.example({"--start-freq " + std::string(high ? "1M" : "100") + " --stop-freq " + std::string(high ? "10M" : "10k") +
                          " --steps 10 --scale lin --amplitude 0.2 --averaging 4 --json",
                      "Linear, 0.2 V, 4 measurements per point", true});
        spec.example({"--start-freq " + lo + " --stop-freq " + hi + " --steps 50 --out /tmp/bode.csv --json", "The table into a CSV file", false});
        spec.example({"--start-freq " + lo + " --stop-freq " + hi + " --steps 100 --calibrate", "Calibration: OUT1 looped to IN1 and IN2", false});
    }
    spec.addStandardOptions();
    return b;
}

}  // namespace bodetool
