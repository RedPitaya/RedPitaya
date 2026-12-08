/**
 * @brief The option table of rp-acquire.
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
    // the start of a generator burst or period (its trigger), on models with outputs
    if (!ctx.available() || ctx.facts().dacPresent) {
        for (const char* e : {"awg_pe", "awg_ne", "awg_ae"}) {
            t.emplace_back(e);
        }
    }
    return t;
}

namespace {

auto declareSettings(ToolSpec& spec, const char* action, SettingsFields& f) -> void {
    const auto c = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("capture.") + name, type, help).action(action); };
    const auto ch = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("channels[].") + name, type, help).action(action); };
    f.samples = c("samples", FieldType::UInt, "Samples per channel").unit("samples");
    f.decimation = c("decimation", FieldType::UInt, "Decimation");
    f.rateHz = c("rate_hz", FieldType::Float, "Sample rate: ADC rate / decimation").unit("Hz");
    f.trigger = c("trigger", FieldType::String, "Trigger source; null with split triggers (channels[].trigger)").nullable();
    f.levelV = c("level_v", FieldType::Float, "Trigger level; null with split triggers or without a level (now, awg)").unit("V").nullable();
    f.preTrigger = c("pre_trigger_samples", FieldType::UInt, "Samples before the trigger").unit("samples");
    f.axi = c("axi", FieldType::Bool, "Captured into the DMA buffer");
    f.bits16 = c("bits16", FieldType::Bool, "16 bit samples");
    f.calibration = c("calibration", FieldType::Bool, "The calibration of the board was used");
    f.split = c("split", FieldType::Bool, "Split trigger: every input by its own --triggerN");
    f.averaging = c("averaging", FieldType::Bool, "The decimation averages the samples (else it takes every Nth)");
    f.channel = ch("channel", FieldType::UInt, "Input");
    f.gain = ch("gain", FieldType::String, "lv or hv; null on a model without the setting").nullable();
    f.coupling = ch("coupling", FieldType::String, "ac or dc; null on a model without the setting").nullable();
    f.chTrigger = ch("trigger", FieldType::String, "Its own trigger (split); null otherwise").nullable();
    f.chLevelV = ch("trigger_level_v", FieldType::Float, "Its trigger level (split); null otherwise").unit("V").nullable();
}

}  // namespace

auto makeAcquire(const board::Context& ctx) -> Acquire {
    Acquire a{ToolSpec("rp-acquire", "Capture the fast ADC inputs: wait for a trigger, return a summary, write the samples to a file."), {}, {}, {}, {}, {}};
    ToolSpec& spec = a.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("rp-acquire [--series|--status] [OPTIONS]");
    spec.description(
        "Waits for the trigger at most --timeout (E_TIMEOUT), does not reset the generator, and ends with E_BUSY while a web "
        "application, the SCPI server, the streaming server or another lease holds the board. Without --json it prints the samples "
        "in volts, a column per channel; with --out the samples go to the file and the summary to the terminal. --triggerN arms "
        "every input by its own trigger (the split trigger of the old acquire_p). --series captures --count times, every capture with "
        "the time of its trigger. The old acquire and acquire_p are separate tools.");

    spec.action("capture").alias("--capture").isDefault().kind(Kind::Configure).help("One capture (the default action)");
    spec.action("series").alias("--series").kind(Kind::Configure).help("--count captures one after the other, each with the time of its trigger and a summary");
    spec.action("status").alias("--status").noOptions().help("What the acquisition does now, from the FPGA registers; takes nothing");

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
        .help("What starts the capture: now, an input crossing --level (pe rising, ne falling, ae either), the external trigger (DIO0_P) "
              "or the start of the generator (awg)");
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
    o("pre_trigger_time", "Trigger").alias("--pre-trigger-time").type(Type::Duration).conflictsWith("pre_trigger")
        .help("The same as a time before the trigger (rounded to samples)");
    o("debounce", "Trigger").type(Type::Duration).range({8e-9, 8.338e-3})
        .help("Debouncer of the external trigger (librp default 500 us; the generator uses the same one)");
    o("trigger_out", "Trigger").alias("--trigger-out").type(Type::Enum).choices({"adc", "off"})
        .help("adc: DIO0_N gives the trigger of the acquisition to another instrument or board; off: DIO0_N is a GPIO again");
    o("averaging", "Capture").type(Type::Enum).choices({"on", "off"}).def(std::string("on"))
        .help("on: the decimation averages the samples; off: it takes every Nth (spikes stay visible)");
    o("count", "Series").type(Type::UInt).range(Range{1, 1000000}).def(uint64_t(10)).help("Captures of --series");
    o("interval", "Series").type(Type::Duration).range({0, 3600}).def(std::string("0s"))
        .help("The least time from the start of one capture of --series to the next (0: at once)");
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

    a.out = files::addOutputOptions(spec, {files::Format::Bin, files::Format::Csv}, "capture");
    a.seriesOut = files::addOutputFields(spec, a.out, "series");

    // capture
    declareSettings(spec, "capture", a.capture.settings);
    a.capture.waitedS = spec.field("capture.waited_s", FieldType::Float, "From the start of the acquisition to the end of the capture").unit("s").action("capture");
    a.capture.triggerTimeNs = spec.field("capture.trigger_time_ns", FieldType::UInt, "The FPGA clock at the trigger (since its start); null with split triggers")
                                  .unit("ns").action("capture").nullable();
    a.capture.chWaitedS = spec.field("channels[].waited_s", FieldType::Float, "From the start to the end of its capture (split); null otherwise")
                              .unit("s").action("capture").nullable();
    a.capture.chTriggerTimeNs = spec.field("channels[].trigger_time_ns", FieldType::UInt, "The FPGA clock at its trigger (split); null otherwise")
                                    .unit("ns").action("capture").nullable();
    a.capture.stats = stats::declareFields(spec, "channels[]", "capture");

    // series
    declareSettings(spec, "series", a.series.settings);
    a.series.count = spec.field("capture.count", FieldType::UInt, "Captures").action("series");
    a.series.intervalS = spec.field("capture.interval_s", FieldType::Float, "The least time from the start of one capture to the next").unit("s").action("series");
    a.series.index = spec.field("series[].index", FieldType::UInt, "0, 1, ...").action("series");
    a.series.triggerTimeNs = spec.field("series[].trigger_time_ns", FieldType::UInt, "The FPGA clock at its trigger").unit("ns").action("series");
    a.series.triggerOffsetS = spec.field("series[].trigger_offset_s", FieldType::Float, "Its trigger after the trigger of the first capture").unit("s").action("series");
    a.series.waitedS = spec.field("series[].waited_s", FieldType::Float, "From its start to its end").unit("s").action("series");
    a.series.chChannel = spec.field("series[].channels[].channel", FieldType::UInt, "Input").action("series");
    a.series.stats = stats::declareFields(spec, "series[].channels[]", "series");

    // status
    const auto st = [&](const char* name, FieldType type, const char* help) { return spec.field(name, type, help).action("status"); };
    a.status.image = st("image", FieldType::String, "The FPGA image (loaded_fpga.inf); null if none").nullable();
    a.status.busyBy = st("busy_by", FieldType::String, "Who holds the acquisition: a web application, a server, a tool, a lease; null if free").nullable();
    a.status.triggerSource = st("acquisition.trigger_source", FieldType::String, "The armed trigger source of input 1: disabled, now, ch1_pe, ...; null without v0.94")
                                 .nullable();
    a.status.triggerState = st("acquisition.trigger_state", FieldType::String, "waiting or triggered; null without v0.94").nullable();
    a.status.split = st("acquisition.split", FieldType::Bool, "The split trigger mode is on; null without v0.94").nullable();
    a.status.decimation = st("acquisition.decimation", FieldType::UInt, "Decimation of input 1; null without v0.94").nullable();
    a.status.averaging = st("acquisition.averaging", FieldType::Bool, "Averaging of the decimation; null without v0.94").nullable();
    a.status.bufferFull = st("acquisition.buffer_full", FieldType::Bool, "The buffer holds a whole capture after the trigger; null without v0.94").nullable();
    a.status.triggerOut = st("acquisition.trigger_out", FieldType::String, "What DIO0_N gives: adc, dac or off; null without v0.94").nullable();
    a.status.axiUser = st("dma[].user", FieldType::String, "input (an AXI capture) or output (rp-generate --axi)");
    a.status.axiChannel = st("dma[].channel", FieldType::UInt, "Its input or output");
    a.status.axiStart = st("dma[].start", FieldType::UInt, "The first byte address");
    a.status.axiEnd = st("dma[].end", FieldType::UInt, "The address after the last byte");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Timeout, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported, rp::cli::Exit::Interrupted});
    // runnableOnMock: a capture now and --status (no trigger to wait for, no file); the unit test runs
    // them on FakeHw (runExamples)
    spec.example({"--json", "16384 samples of every input now: levels, frequency, preview", true});
    spec.example({"-n 16384 --decimation 8 -t ch1_pe -l 0.1 --timeout 2s --json", "Wait at most 2 s for a rising edge of input 1 at 0.1 V", false});
    spec.example({"--decimation 64 --out /root/cap.bin --json", "Write the samples to a BIN file (rpsa_client -c converts it)", false});
    spec.example({"--trigger1 ch1_pe --level1 0.1 --trigger2 ch2_ne --level2 -0.1 --json", "Each input by its own trigger (split trigger)", false});
    spec.example({"--axi --samples 1M --out tcp://192.168.1.10:9000 --json", "A million samples per input into the DMA buffer, sent to a host", false});
    spec.example({"--series --count 20 -t ext_pe -n 2048 --out /root/series.bin --json", "20 captures on the external trigger into one file", false});
    spec.example({"-t ch1_pe -l 0.2 --pre-trigger-time 10us --averaging off --json", "10 us before the trigger, without averaging", false});
    spec.example({"--status --json", "What the acquisition does now", true});
    spec.addStandardOptions();
    return a;
}

}  // namespace acqtool
