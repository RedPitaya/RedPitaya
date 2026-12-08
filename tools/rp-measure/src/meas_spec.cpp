/**
 * @brief The option table of rp-measure.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "meas_spec.h"

namespace meastool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;
namespace files = rp::cli::files;
namespace stats = rp::cli::stats;

auto measureWaveforms() -> const std::vector<std::string>& {
    static const std::vector<std::string> w = {"sine", "square", "triangle", "ramp_up", "ramp_down"};
    return w;
}

auto makeMeasure(const board::Context& ctx) -> Measure {
    Measure m{ToolSpec("rp-measure", "Stimulus -> response: generate on an output, capture the inputs from the start of the stimulus, return gain, phase and delay."),
              {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = m.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("rp-measure -c OUT -f FREQ -a VPP [OPTIONS]");
    spec.description(
        "The capture starts with the stimulus: the inputs wait for the trigger of the generator, then the output is turned on. "
        "Every input gets the amplitude and phase of the stimulus frequency (a DFT over whole periods), the gain and phase "
        "shift against the reference (the given sine, or a measured input with --reference N) and the delay (a sine: from the "
        "phase; another waveform: the 50 % point of its first move). The output is off afterwards unless --keep. The trigger of the generator comes "
        "from output 1: with --channel 2 output 1 is restarted with it. E_BUSY while a web application, a server or another "
        "lease holds the board.");

    const bool known = ctx.available();
    const board::BoardFacts* f = known ? &ctx.facts() : nullptr;
    std::vector<std::string> outputs = board::dacChannels(ctx);
    if (outputs.empty()) {
        outputs = {"1", "2"};  // the 4-Input: every call ends with E_UNSUPPORTED
        spec.description(spec.descriptionText() + " This board model has no outputs: every call ends with E_UNSUPPORTED.");
    }
    const std::vector<std::string> inputs = board::adcChannels(ctx);
    std::vector<std::string> inputChoices = inputs;
    inputChoices.push_back("all");
    std::vector<std::string> references = {"nominal"};
    references.insert(references.end(), inputs.begin(), inputs.end());

    const auto o = [&](const char* name, const char* group) -> rp::cli::OptionSpec& { return spec.option(name).group(group); };
    o("channel", "Stimulus").shortName('c').type(Type::Enum).choices(outputs).def(std::string("1")).help("The output of the stimulus");
    o("wave", "Stimulus").shortName('w').type(Type::Enum).choices(measureWaveforms()).def(std::string("sine")).help("Waveform");
    o("freq", "Stimulus").shortName('f').type(Type::Float).unit("Hz").range(board::genFrequency(ctx)).required().help("Frequency of the stimulus");
    std::optional<Range> vpp;
    if (const auto peak = board::genAmplitude(ctx, 1)) {
        vpp = Range{0, peak->max * 2};
    }
    o("amplitude", "Stimulus").shortName('a').type(Type::Float).unit("Vpp").range(vpp).required().help("Peak-to-peak amplitude");
    o("offset", "Stimulus").type(Type::Float).unit("V").range(board::genOffset(ctx, 1)).def(0.0).help("DC offset");
    o("phase", "Stimulus").type(Type::Float).unit("deg").range({-360, 360}).def(0.0).help("Phase of the stimulus at its start");
    o("burst_count", "Stimulus").alias("--burst-count").type(Type::UInt).range({1, 65535}).help("Periods of one burst instead of a continuous signal");
    o("keep", "Stimulus").help("Leave the output on afterwards (else amplitude and offset 0, off)");

    o("input", "Inputs").shortName('i').type(Type::Enum).choices(inputChoices).repeatable().help("Inputs to measure (all by default)");
    o("reference", "Inputs").type(Type::Enum).choices(references).def(std::string("nominal"))
        .help("Gain and phase against: nominal (the given sine) or input N (a measured stimulus, e.g. a loop of the output)");
    if (!known || f->adcLvHv) {
        o("gain", "Inputs").type(Type::Enum).choices({"lv", "hv"}).help("Input range of every input: lv (1:1) or hv (1:20)");
        for (const auto& c : inputs) {
            spec.option("gain" + c).group("Inputs").type(Type::Enum).choices({"lv", "hv"}).conflictsWith("gain").help("Input range of input " + c);
        }
    }
    if (!known || f->adcAcDc) {
        o("coupling", "Inputs").type(Type::Enum).choices({"ac", "dc"}).help("Coupling of every input (default ac)");
        for (const auto& c : inputs) {
            spec.option("coupling" + c).group("Inputs").type(Type::Enum).choices({"ac", "dc"}).conflictsWith("coupling").help("Coupling of input " + c);
        }
    }
    o("calibration", "Inputs").type(Type::Bool).def(true).help("Use the calibration of the board (outputs and inputs)");

    o("periods", "Capture").type(Type::UInt).range({2, 10000}).def(uint64_t(10))
        .help("Periods of the stimulus the capture holds at least: the decimation is chosen for it (without --decimation)");
    o("samples", "Capture").shortName('n').type(Type::Size).unit("samples").range(Range{16, 16384}).def(uint64_t(16384)).help("Samples per input");
    o("decimation", "Capture").type(Type::UInt).range(board::decimationRange()).help("1, 2, 4, 8, 16, 17 ... 65536 (chosen from --periods if not given)");
    o("pre_trigger_time", "Capture").alias("--pre-trigger-time").type(Type::Duration).help("Time before the start of the stimulus in the capture");
    o("debug_registers", "Capture").alias("--debug-registers").hidden().help("Print the FPGA registers librp writes");
    spec.addTimeoutOption("5s");
    m.out = files::addOutputOptions(spec, {files::Format::Bin, files::Format::Csv});

    const auto st = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("stimulus.") + name, type, help); };
    m.channel = st("channel", FieldType::UInt, "Output");
    m.waveform = st("waveform", FieldType::String, "sine, square, triangle, ramp_up, ramp_down");
    m.frequencyHz = st("frequency_hz", FieldType::Float, "Frequency").unit("Hz");
    m.amplitudeVpp = st("amplitude_vpp", FieldType::Float, "Peak-to-peak amplitude").unit("Vpp");
    m.offsetV = st("offset_v", FieldType::Float, "DC offset").unit("V");
    m.phaseDeg = st("phase_deg", FieldType::Float, "Phase at the start").unit("deg");
    m.burstCount = st("burst_count", FieldType::UInt, "Periods of the burst; null: continuous").nullable();
    m.kept = st("kept", FieldType::Bool, "The output is still on (--keep)");
    const auto cap = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("capture.") + name, type, help); };
    m.samples = cap("samples", FieldType::UInt, "Samples per input").unit("samples");
    m.decimation = cap("decimation", FieldType::UInt, "Decimation");
    m.rateHz = cap("rate_hz", FieldType::Float, "Sample rate").unit("Hz");
    m.preTrigger = cap("pre_trigger_samples", FieldType::UInt, "Samples before the start of the stimulus").unit("samples");
    m.windowPeriods = cap("window_periods", FieldType::UInt, "Whole periods of the stimulus in the DFT");
    m.windowS = cap("window_s", FieldType::Float, "Length of the DFT window from the start of the stimulus").unit("s");
    m.reference = cap("reference", FieldType::String, "nominal or input N");
    const auto in = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("inputs[].") + name, type, help); };
    m.input = in("channel", FieldType::UInt, "Input");
    m.range = in("range", FieldType::String, "lv or hv; null on a model without the setting").nullable();
    m.coupling = in("coupling", FieldType::String, "ac or dc; null on a model without the setting").nullable();
    m.amplitudeV = in("amplitude_v", FieldType::Float, "Peak amplitude at the stimulus frequency").unit("V");
    m.phase = in("phase_deg", FieldType::Float, "Phase at the stimulus frequency (cosine) against the start of the stimulus").unit("deg");
    m.gain = in("gain", FieldType::Float, "Amplitude against the reference; null without a reference (nominal of a non-sine)").nullable();
    m.gainDb = in("gain_db", FieldType::Float, "The gain in dB").unit("dB").nullable();
    m.phaseShiftDeg = in("phase_shift_deg", FieldType::Float, "Phase against the reference, -180..180").unit("deg").nullable();
    m.delayS = in("delay_s", FieldType::Float,
                  "A sine: the time its phase lags the reference (within half a period, a lead is negative); another waveform: from the start of the stimulus "
                  "to the 50 % point of the first move of the input; null if none")
                   .unit("s")
                   .nullable();
    m.stats = stats::declareFields(spec, "inputs[]");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Timeout, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported, rp::cli::Exit::Interrupted});
    if (!board::dacChannels(ctx).empty()) {
        // runnableOnMock: the capture waits for the generator only; the unit test runs them on FakeHw
        spec.example({"-c 1 -f 10k -a 1 --json", "A 10 kHz sine on output 1: gain, phase and delay of every input", true});
        spec.example({"-c 1 -f 1k -a 0.5 --reference 1 --input 2 --json", "Input 2 against input 1 (output 1 looped to input 1)", true});
        spec.example({"-c 2 -w square -f 100k -a 1 --burst-count 1 --pre-trigger-time 2us --json", "The delay of one square period", true});
    }
    spec.addStandardOptions();
    return m;
}

}  // namespace meastool
