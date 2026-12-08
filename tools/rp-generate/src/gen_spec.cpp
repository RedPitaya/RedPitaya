/**
 * @brief The option table of rp-generate.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_spec.h"

namespace gentool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;

namespace {

auto declareChannel(ToolSpec& spec, const char* action, ChannelFields& f) -> void {
    const auto c = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("channels[].") + name, type, help).action(action); };
    f.channel = c("channel", FieldType::UInt, "Output 1 or 2");
    f.enabled = c("enabled", FieldType::Bool, "The output is on (the FPGA register); null if the v0.94 image is not loaded").nullable();
    f.state = c("state", FieldType::String,
                "on, off; ready: set with --no-start, waits for rp-generate --start; changed_elsewhere: the registers do not match what "
                "rp-generate set (the SCPI server or a web application changed it); unknown: not set by rp-generate since the boot, or the "
                "image is not v0.94");
    f.waveform = c("waveform", FieldType::String, "sine, square, triangle, ramp_up, ramp_down, dc, dc_neg, pwm, sweep, noise, arbitrary").nullable();
    f.arb = c("arb", FieldType::String, "The ARB signal or the file (--arb-file) of an arbitrary waveform").nullable();
    f.frequencyHz = c("frequency_hz", FieldType::Float, "Frequency (the start of a sweep)").unit("Hz").nullable();
    f.sweepToHz = c("sweep_to_hz", FieldType::Float, "The end frequency of a sweep").unit("Hz").nullable();
    f.sweepMode = c("sweep_mode", FieldType::String, "linear or log").nullable();
    f.sweepDir = c("sweep_dir", FieldType::String, "normal or up_down").nullable();
    f.amplitudeVpp = c("amplitude_vpp", FieldType::Float, "Peak-to-peak amplitude").unit("Vpp").nullable();
    f.offsetV = c("offset_v", FieldType::Float, "DC offset").unit("V").nullable();
    f.phaseDeg = c("phase_deg", FieldType::Float, "Phase").unit("deg").nullable();
    f.dutyPct = c("duty_pct", FieldType::Float, "Duty cycle of pwm").unit("%").nullable();
    f.riseTimeS = c("rise_time_s", FieldType::Float, "Rise time of the edges").unit("s").nullable();
    f.fallTimeS = c("fall_time_s", FieldType::Float, "Fall time of the edges").unit("s").nullable();
    f.load = c("load", FieldType::String, "hiz or 50ohm (models with the load setting)").nullable();
    f.gain = c("gain", FieldType::String, "x1 or x5 (models with the x5 gain)").nullable();
    f.trigger = c("trigger", FieldType::String, "internal, ext_pe, ext_ne").nullable();
    f.burstCount = c("burst_count", FieldType::UInt, "Periods in a burst; null: continuous").nullable();
    f.burstRepetitions = c("burst_repetitions", FieldType::UInt, "Bursts; 65536: endless").nullable();
    f.burstPeriodS = c("burst_period_s", FieldType::Float, "From the start of one burst to the next").unit("s").nullable();
    f.initLevelV = c("init_level_v", FieldType::Float, "The level before the signal starts").unit("V").nullable();
    f.lastLevelV = c("last_level_v", FieldType::Float, "The level after the bursts").unit("V").nullable();
    f.holdLast = c("hold_last", FieldType::Bool, "After the bursts the output holds the last sample of the waveform").nullable();
    f.debounceS = c("debounce_s", FieldType::Float, "The debouncer of the external trigger (both outputs)").unit("s").nullable();
    f.tempProtection = c("temp_protection", FieldType::Bool, "The output turns off when the DAC overheats (250-12)").nullable();
    f.tempAlarm = c("temp_alarm", FieldType::Bool, "The DAC has overheated since the alarm was reset (250-12; status only)").nullable();
    f.axi = c("axi", FieldType::Bool, "The waveform plays from the DMA memory (--axi)").nullable();
    f.calibration = c("calibration", FieldType::Bool, "The calibration of the board was used").nullable();
    f.setBy = c("set_by", FieldType::String, "Who set it last: rp-generate and its pid").nullable();
    f.setAt = c("set_at", FieldType::Int, "When it was set (unix time)").nullable();
}

}  // namespace

auto waveforms() -> const std::vector<std::string>& {
    static const std::vector<std::string> w = {"sine", "square", "triangle", "ramp_up", "ramp_down", "dc", "dc_neg", "pwm", "sweep", "noise", "arbitrary"};
    return w;
}

auto makeGenerate(const board::Context& ctx) -> Generate {
    Generate g{ToolSpec("rp-generate", "Generate a signal on the fast DAC outputs, show and stop them."), {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = g.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("rp-generate [--status|--stop|--start|--trigger-now] [OPTIONS]");
    spec.description(
        "The generator keeps running after rp-generate ends; --stop turns it off (amplitude and offset 0). Two outputs "
        "with different settings start together: set each with --no-start, then '--start --channel all --sync'. "
        "It ends with E_BUSY while a web application, the SCPI server, the streaming server or another lease holds the "
        "board. The old generate (the positional form of the production scripts) is a separate tool.");

    std::vector<std::string> channels = board::dacChannels(ctx);
    const bool outputs = !channels.empty();
    if (!outputs) {
        // the 4-Input: no outputs; the channel still parses so that every action says why (E_UNSUPPORTED)
        channels = {"1", "2"};
        spec.description(spec.descriptionText() + " This board model has no outputs: every action ends with E_UNSUPPORTED.");
    }
    channels.push_back("all");

    spec.action("set").alias("--set").isDefault().kind(Kind::Configure).help("Set the channel and turn it on (the default action)");
    spec.action("status").alias("--status").option("channel").help("Show what the outputs generate (all channels by default)");
    spec.action("stop").alias("--stop").option("channel").option("debug_registers").kind(Kind::Configure).help(
        "Turn the outputs off: amplitude and offset 0 (all channels by default)");
    spec.action("start").alias("--start").option("channel").option("sync").option("debug_registers").kind(Kind::Configure).help(
        "Turn on the outputs set with --no-start (all such channels by default)");
    spec.action("trigger_now").alias("--trigger-now").option("channel").option("debug_registers").kind(Kind::Configure).help(
        "Trigger the outputs once more from the program: the bursts of an internal trigger start again (all channels by default)");

    const auto o = [&](const char* name) -> rp::cli::OptionSpec& { return spec.option(name).group("Signal"); };
    o("channel").shortName('c').type(Type::Enum).choices(channels).help("Output (all: every one)");
    o("wave").shortName('w').type(Type::Enum).choices(waveforms()).def(std::string("sine")).help("Waveform");
    o("arb").type(Type::String).valueName("NAME").help("A signal of the ARB manager, for --wave arbitrary");
    o("arb_file").alias("--arb-file").type(Type::Path).valueName("PATH").help(
        "An arbitrary waveform in volts: CSV with one value per line, or BIN v1 (its first channel in volts); up to 16384 "
        "samples, played --freq times a second; the amplitude comes from the file");
    o("freq").shortName('f').type(Type::Float).unit("Hz").range(board::genFrequency(ctx)).help("Frequency; the start of a sweep");
    std::optional<Range> vpp;
    if (const auto peak = board::genAmplitude(ctx, 1)) {
        vpp = Range{0, peak->max * 2};
    }
    o("amplitude").shortName('a').type(Type::Float).unit("Vpp").range(vpp).help("Peak-to-peak amplitude; half the limit into 50 Ohm");
    o("offset").type(Type::Float).unit("V").range(board::genOffset(ctx, 1)).def(0.0).help("DC offset; |amplitude|/2 + |offset| within the limit");
    o("phase").type(Type::Float).unit("deg").range({-360, 360}).help("Phase");
    o("duty").type(Type::Float).unit("%").range({0, 100}).help("Duty cycle of --wave pwm");
    o("rise_time").alias("--rise-time").type(Type::Duration).help("Rise time of the edges (models that set it)");
    o("fall_time").alias("--fall-time").type(Type::Duration).help("Fall time of the edges (models that set it)");
    o("load").type(Type::Enum).choices({"hiz", "50ohm"}).help("The load the amplitude is for (models with the setting)");
    o("gain").type(Type::Enum).choices({"x1", "x5"}).help("Output gain (models with the x5 gain)");
    o("sweep_to").alias("--sweep-to").type(Type::Float).unit("Hz").range(board::genFrequency(ctx)).help("The end frequency of --wave sweep");
    o("sweep_mode").alias("--sweep-mode").type(Type::Enum).choices({"linear", "log"}).requiresOption("sweep_to").help("Sweep mode");
    o("sweep_dir").alias("--sweep-dir").type(Type::Enum).choices({"normal", "up_down"}).requiresOption("sweep_to").help("Sweep direction");
    o("burst_count").alias("--burst-count").type(Type::UInt).range({1, 65535}).help("Periods in a burst: burst mode");
    o("burst_repetitions").alias("--burst-repetitions").type(Type::UInt).range({1, 65536}).requiresOption("burst_count").help("Bursts; 65536: endless");
    o("burst_period").alias("--burst-period").type(Type::Duration).range({1e-6, 4}).requiresOption("burst_count").help("From the start of one burst to the next");
    o("axi").requiresOption("arb_file").help(
        "Play --arb-file from the DMA memory: longer than 16384 samples, continuously; --freq is the repetition rate of the "
        "file (the nearest the decimation of the DAC rate gives); the memory stays taken until --stop");
    o("init_level").alias("--init-level").type(Type::Float).unit("V").range(board::genOffset(ctx, 1)).help(
        "The level of the output before the signal starts, e.g. while it waits for an external trigger (default: the offset)");
    o("last_level").alias("--last-level").type(Type::Float).unit("V").range(board::genOffset(ctx, 1)).requiresOption("burst_count").help(
        "The level after the bursts (default: the offset)");
    o("hold_last").alias("--hold-last").requiresOption("burst_count").help("After the bursts hold the last sample of the waveform");
    o("trigger").type(Type::Enum).choices({"internal", "ext_pe", "ext_ne"}).def(std::string("internal")).help(
        "What starts the signal; internal: at once and on --trigger-now");
    o("debounce").type(Type::Duration).range({8e-9, 8.338e-3}).help("Debouncer of the external trigger (both outputs; librp default 500 us)");
    o("trigger_out").alias("--trigger-out").type(Type::Enum).choices({"dac", "off"}).help(
        "dac: DIO0_N gives the trigger of the generator to another instrument or board; off: DIO0_N is a GPIO again");
    o("temp_protection").alias("--temp-protection").type(Type::Enum).choices({"on", "off"}).help(
        "Turn the output off when the DAC overheats (250-12)");
    o("no_start").alias("--no-start").help("Set the output and leave it off: --start turns it on");
    o("sync").help("--start: turn both outputs on with one register write and restart them in phase");
    o("calibration").type(Type::Bool).def(true).help("Use the calibration of the board");
    o("debug_registers").alias("--debug-registers").hidden().help("Print the FPGA registers librp writes");

    // the fields of the result: one set per action, the same names
    declareChannel(spec, "set", g.set);
    declareChannel(spec, "status", g.status);
    declareChannel(spec, "stop", g.stop);
    declareChannel(spec, "start", g.start);
    declareChannel(spec, "trigger_now", g.trigger);
    const char* trigOut = "What DIO0_N gives: dac (the trigger of the generator), adc (of the acquisition), off (a GPIO)";
    g.setTriggerOut = spec.field("trigger_out", FieldType::String, trigOut).action("set").nullable();
    g.statusTriggerOut = spec.field("trigger_out", FieldType::String, trigOut).action("status").nullable();

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported});
    // runnableOnMock: no external signal and no file needed; the unit test runs them in this order on
    // FakeHw (runExamples). --start --sync needs output 2 set with --no-start as well.
    if (outputs) {  // the 4-Input has none
        spec.example({"--channel 1 --freq 1k --amplitude 1 --json", "A 1 kHz sine of 1 Vpp on output 1", true});
        spec.example({"-c 2 -w square -f 10k -a 500m --offset 0.25", "A square wave with an offset", true});
        spec.example({"-c 1 -w sweep -f 1k --sweep-to 100k --sweep-mode log -a 1", "A logarithmic sweep", true});
        spec.example({"-c 1 -f 1M -a 1 --burst-count 3 --burst-period 1ms", "Bursts of 3 periods every millisecond", true});
        spec.example({"--trigger-now -c 1", "Repeat the bursts of output 1", true});
        spec.example({"-c 1 -f 10k -a 1 --burst-count 1 --trigger ext_pe --debounce 1us --init-level 0 --last-level 0",
                      "One period on every rising edge of the external trigger", true});
        spec.example({"-c 1 --arb-file pulse.csv -f 1k --trigger-out dac", "A waveform from a file, its trigger on DIO0_N", false});
        spec.example({"-c 1 -f 1k -a 1 --no-start", "Set output 1 and leave it off (output 2 the same way)", true});
        spec.example({"--start -c all --sync", "Then turn both on together", false});
    }
    spec.example({"--status --json", "What the outputs generate now", true});
    spec.example({"--stop", "Turn every output off", true});
    spec.addStandardOptions();
    return g;
}

}  // namespace gentool
