/**
 * @brief The option table of generate (named form).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "gen_spec.h"

#include <cctype>
#include <cstring>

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
                "on, off; changed_elsewhere: the registers do not match what generate set (the SCPI server or a web application changed it); "
                "unknown: not set by generate since the boot, or the image is not v0.94");
    f.waveform = c("waveform", FieldType::String, "sine, square, triangle, ramp_up, ramp_down, dc, dc_neg, pwm, sweep, noise, arbitrary").nullable();
    f.arb = c("arb", FieldType::String, "The ARB signal of an arbitrary waveform").nullable();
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
    f.calibration = c("calibration", FieldType::Bool, "The calibration of the board was used").nullable();
    f.setBy = c("set_by", FieldType::String, "Who set it last: generate (named or positional form) and its pid").nullable();
    f.setAt = c("set_at", FieldType::Int, "When it was set (unix time)").nullable();
}

}  // namespace

auto waveforms() -> const std::vector<std::string>& {
    static const std::vector<std::string> w = {"sine", "square", "triangle", "ramp_up", "ramp_down", "dc", "dc_neg", "pwm", "sweep", "noise", "arbitrary"};
    return w;
}

auto isNamedForm(int argc, char** argv) -> bool {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strncmp(argv[i], "--", 2) == 0) {
            return true;
        }
    }
    // a short option first ("-c 1 -f 1k"): the old tool takes the first argument for the channel and
    // answers anything that starts with '-' with its usage and 255; "-h" and "-1" stay with it
    if (argc > 1 && argv[1] != nullptr && argv[1][0] == '-' && std::isalpha(static_cast<unsigned char>(argv[1][1])) != 0) {
        return std::strcmp(argv[1], "-h") != 0;
    }
    return false;
}

auto makeGenerate(const board::Context& ctx) -> Generate {
    Generate g{ToolSpec("generate", "Generate a signal on the fast DAC outputs, show and stop them."), {}, {}, {}};
    ToolSpec& spec = g.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("generate [--status|--stop] [OPTIONS]\n       generate CHANNEL AMPLITUDE_VPP FREQUENCY[,END] [x1|x5] [WAVEFORM|ARB] [HiZ|50Ohm] [-c] [-d]");
    spec.description(
        "The generator keeps running after generate ends; --stop or a frequency of 0 in the positional form turns it off. "
        "The positional form of the old tool works as before, by the old code; an argument that starts with --, or a short "
        "option first (-c 1 -f 1k), selects "
        "the named form. The named form ends with E_BUSY while a web application, the SCPI server, the streaming server "
        "or another lease holds the board.");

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
    spec.action("stop").alias("--stop").option("channel").kind(Kind::Configure).help("Turn the outputs off (all channels by default)");

    const auto o = [&](const char* name) -> rp::cli::OptionSpec& { return spec.option(name).group("Signal"); };
    o("channel").shortName('c').type(Type::Enum).choices(channels).help("Output (all: every one)");
    o("wave").shortName('w').type(Type::Enum).choices(waveforms()).def(std::string("sine")).help("Waveform");
    o("arb").type(Type::String).valueName("NAME").help("A signal of the ARB manager, for --wave arbitrary");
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
    o("trigger").type(Type::Enum).choices({"internal", "ext_pe", "ext_ne"}).def(std::string("internal")).help("What starts the signal");
    o("calibration").type(Type::Bool).def(true).help("Use the calibration of the board");
    o("debug_registers").alias("--debug-registers").hidden().help("Print the FPGA registers librp writes");

    // the fields of the result: one set per action, the same names
    declareChannel(spec, "set", g.set);
    declareChannel(spec, "status", g.status);
    declareChannel(spec, "stop", g.stop);

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported});
    if (outputs) {  // the 4-Input has none
        spec.example({"--channel 1 --freq 1k --amplitude 1 --json", "A 1 kHz sine of 1 Vpp on output 1", false});
        spec.example({"-c 2 -w square -f 10k -a 500m --offset 0.25", "A square wave with an offset", false});
        spec.example({"-c 1 -w sweep -f 1k --sweep-to 100k --sweep-mode log -a 1", "A logarithmic sweep", false});
        spec.example({"-c 1 -f 1M -a 1 --burst-count 3 --burst-period 1ms", "Bursts of 3 periods every millisecond", false});
    }
    spec.example({"--status --json", "What the outputs generate now", false});
    spec.example({"--stop", "Turn every output off", false});
    spec.addStandardOptions();
    return g;
}

}  // namespace gentool
