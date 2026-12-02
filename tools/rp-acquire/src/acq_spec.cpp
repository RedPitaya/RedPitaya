/**
 * @brief The option table of acquire (named form) and the choice of the form.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "acq_spec.h"


namespace acqtool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;
namespace files = rp::cli::files;
namespace stats = rp::cli::stats;

auto triggerChoices(const board::Context& ctx) -> std::vector<std::string> {
    std::vector<std::string> t = {"now"};
    for (const auto& c : board::adcChannels(ctx)) {
        for (const char* e : {"_pe", "_ne", "_ae"}) {
            t.push_back("ch" + c + e);
        }
    }
    for (const char* e : {"ext_pe", "ext_ne", "ext_ae"}) {
        t.emplace_back(e);
    }
    return t;
}

auto makeAcquire(const board::Context& ctx) -> Acquire {
    Acquire a{ToolSpec("rp-acquire", "Capture the fast ADC inputs: wait for a trigger, return a summary, write the samples to a file."), {}, {}, {}, {}, {}, {}, {}, {}, {},
              {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = a.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("rp-acquire [OPTIONS]");
    spec.description(
        "Waits for the trigger at most --timeout (E_TIMEOUT), does not reset the generator, and ends with E_BUSY while a web "
        "application, the SCPI server, the streaming server or another lease holds the board. Without --json it prints the samples "
        "in volts, a column per channel; with --out the samples go to the file and the summary to the terminal. --triggerN arms "
        "every input by its own trigger (the split trigger of the old acquire_p). The old acquire and acquire_p are separate tools.");

    const bool known = ctx.available();
    const board::BoardFacts* f = known ? &ctx.facts() : nullptr;
    std::vector<std::string> channels = board::adcChannels(ctx);
    std::vector<std::string> channelChoices = channels;
    channelChoices.push_back("all");

    const auto o = [&](const char* name, const char* group) -> rp::cli::OptionSpec& { return spec.option(name).group(group); };
    o("samples", "Capture").shortName('n').type(Type::Size).unit("samples").range(Range{1, 64.0 * 1024 * 1024}).def(uint64_t(board::kAdcBufferSamples))
        .help("Samples per channel: up to 16384, with --axi up to the DMA buffer of the board");
    o("decimation", "Capture").type(Type::UInt).range(board::decimationRange()).def(uint64_t(1))
        .help("1, 2, 4, 8, 16, 17 ... 65536: the sample rate is the ADC rate / decimation");
    o("channel", "Capture").type(Type::Enum).choices(channelChoices).repeatable()
        .help("Inputs in the result and the file (all by default); every input is captured");
    if (!known || f->adcLvHv) {
        o("gain", "Inputs").type(Type::Enum).choices({"lv", "hv"}).help("Input range of every input: lv (1:1, about +-1 V) or hv (1:20, about +-20 V)");
        for (const auto& c : channels) {
            const std::string name = "gain" + c;
            spec.option(name).group("Inputs").type(Type::Enum).choices({"lv", "hv"}).conflictsWith("gain").help("Input range of input " + c);
        }
    }
    if (!known || f->adcAcDc) {
        o("coupling", "Inputs").type(Type::Enum).choices({"ac", "dc"}).help("Coupling of every input (default ac)");
        for (const auto& c : channels) {
            const std::string name = "coupling" + c;
            spec.option(name).group("Inputs").type(Type::Enum).choices({"ac", "dc"}).conflictsWith("coupling").help("Coupling of input " + c);
        }
    }
    o("trigger", "Trigger").shortName('t').type(Type::Enum).choices(triggerChoices(ctx)).def(std::string("now"))
        .help("What starts the capture: now, an input crossing --level (pe rising, ne falling, ae either) or the external trigger (DIO0_P)");
    o("level", "Trigger").shortName('l').type(Type::Float).unit("V").def(0.0).help("Trigger level of the input (or of the external trigger)");
    // split trigger (acquire_p): every input armed and waited for by its own trigger
    for (const auto& c : channels) {
        spec.option("trigger" + c).group("Split trigger").type(Type::Enum).choices(triggerChoices(ctx)).conflictsWith("trigger").conflictsWith("level")
            .help("The trigger of input " + c + " alone (split trigger); only the inputs with one are captured");
        spec.option("level" + c).group("Split trigger").type(Type::Float).unit("V").requiresOption("trigger" + c).conflictsWith("level")
            .help("Trigger level of --trigger" + c + " (default 0)");
    }
    o("hysteresis", "Trigger").type(Type::Float).unit("V").range(Range{0, 20}).help("Trigger hysteresis (librp default if not given)");
    o("pre_trigger", "Trigger").alias("--pre-trigger").type(Type::Size).unit("samples").def(uint64_t(0))
        .help("Samples before the trigger in the capture (0: the capture starts at the trigger)");
    o("calibration", "Inputs").type(Type::Bool).def(true).help("Use the calibration of the board");
    o("equalization", "Inputs").help("Equalization filter in the FPGA (models with the filter)");
    o("shaping", "Inputs").help("Shaping filter in the FPGA (models with the filter)");
    o("bypass", "Inputs").help("Bypass the filters in the FPGA");
    if (!known || f->adc16BitMode) {
        o("bits16", "Capture").alias("--16bit").help("16 bit samples (models that have the mode)");
    }
    o("axi", "Capture").help("Capture into the DMA buffer: more than 16384 samples");
    o("int", "Capture").help("Wait for the trigger and the end by the interrupt instead of polling");
    o("debug_registers", "Capture").alias("--debug-registers").hidden().help("Print the FPGA registers librp writes");
    spec.addTimeoutOption("10s");

    a.out = files::addOutputOptions(spec, {files::Format::Bin, files::Format::Csv});

    const auto c = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("capture.") + name, type, help); };
    a.samples = c("samples", FieldType::UInt, "Samples per channel").unit("samples");
    a.decimation = c("decimation", FieldType::UInt, "Decimation");
    a.rateHz = c("rate_hz", FieldType::Float, "Sample rate: ADC rate / decimation").unit("Hz");
    a.trigger = c("trigger", FieldType::String, "Trigger source; null with split triggers (channels[].trigger)").nullable();
    a.levelV = c("level_v", FieldType::Float, "Trigger level; null with split triggers").unit("V").nullable();
    a.preTrigger = c("pre_trigger_samples", FieldType::UInt, "Samples before the trigger").unit("samples");
    a.waitedS = c("waited_s", FieldType::Float, "From the start of the acquisition to the end of the capture").unit("s");
    a.axi = c("axi", FieldType::Bool, "Captured into the DMA buffer");
    a.bits16 = c("bits16", FieldType::Bool, "16 bit samples");
    a.calibration = c("calibration", FieldType::Bool, "The calibration of the board was used");
    a.split = c("split", FieldType::Bool, "Split trigger: every input by its own --triggerN");
    a.channel = spec.field("channels[].channel", FieldType::UInt, "Input");
    a.gain = spec.field("channels[].gain", FieldType::String, "lv or hv; null on a model without the setting").nullable();
    a.coupling = spec.field("channels[].coupling", FieldType::String, "ac or dc; null on a model without the setting").nullable();
    a.chTrigger = spec.field("channels[].trigger", FieldType::String, "Its own trigger (split); null otherwise").nullable();
    a.chLevelV = spec.field("channels[].trigger_level_v", FieldType::Float, "Its trigger level (split); null otherwise").unit("V").nullable();
    a.chWaitedS = spec.field("channels[].waited_s", FieldType::Float, "From the start to the end of its capture (split); null otherwise").unit("s").nullable();
    a.stats = stats::declareFields(spec, "channels[]");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Timeout, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported, rp::cli::Exit::Interrupted});
    spec.example({"--json", "16384 samples of every input now: levels, frequency, preview", false});
    spec.example({"-n 16384 --decimation 8 -t ch1_pe -l 0.1 --timeout 2s --json", "Wait at most 2 s for a rising edge of input 1 at 0.1 V", false});
    spec.example({"--decimation 64 --out /root/cap.bin --json", "Write the samples to a BIN file (rpsa_client -c converts it)", false});
    spec.example({"--trigger1 ch1_pe --level1 0.1 --trigger2 ch2_ne --level2 -0.1 --json", "Each input by its own trigger (split trigger)", false});
    spec.example({"--axi --samples 1M --out tcp://192.168.1.10:9000 --json", "A million samples per input into the DMA buffer, sent to a host", false});
    spec.addStandardOptions();
    return a;
}

}  // namespace acqtool
