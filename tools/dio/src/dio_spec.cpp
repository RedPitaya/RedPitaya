/**
 * @brief The option table of dio.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "dio_spec.h"

#include <cstdlib>

namespace diotool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;

namespace {

constexpr int kDioP0 = 8;    // RP_DIO0_P
constexpr int kDioN0 = 19;   // RP_DIO0_N
constexpr int kDioMax = 10;  // RP_DIO10_P / _N

auto declarePins(ToolSpec& spec, const char* action, PinFields& f) -> void {
    f.name = spec.field("pins[].name", FieldType::String, "DIO0_P .., DIO0_N .., LED0 ..").action(action);
    f.direction = spec.field("pins[].direction", FieldType::String, "in or out (a LED is always out)").action(action);
    f.level = spec.field("pins[].level", FieldType::UInt, "0 or 1: the level on the pin (of an output: the one it drives)").action(action);
}

}  // namespace

auto digitalPins(const board::Context& ctx) -> std::vector<std::string> {
    std::vector<std::string> pins;
    for (int i = 0; i < 8; ++i) {
        pins.push_back("LED" + std::to_string(i));
    }
    for (const auto& p : board::gpioPins(ctx)) {
        pins.push_back(p);
    }
    return pins;
}

auto analogInputs(const board::Context& ctx) -> std::vector<std::string> {
    std::vector<std::string> v;
    for (const auto& c : board::slowAdcChannels(ctx)) {
        v.push_back("AIN" + c);
    }
    return v;
}

auto analogOutputs(const board::Context& ctx) -> std::vector<std::string> {
    std::vector<std::string> v;
    for (const auto& c : board::slowDacChannels(ctx)) {
        v.push_back("AOUT" + c);
    }
    return v;
}

auto isLed(const std::string& name) -> bool {
    return name.rfind("LED", 0) == 0;
}

auto dpinOf(const std::string& name) -> std::optional<int> {
    if (isLed(name) && name.size() == 4 && name[3] >= '0' && name[3] <= '7') {
        return name[3] - '0';
    }
    if (name.rfind("DIO", 0) == 0 && name.size() >= 6) {
        const auto us = name.find('_');
        if (us == std::string::npos || us + 2 != name.size()) {
            return std::nullopt;
        }
        const std::string num = name.substr(3, us - 3);
        if (num.empty() || num.size() > 2 || num.find_first_not_of("0123456789") != std::string::npos) {
            return std::nullopt;
        }
        const int n = std::atoi(num.c_str());
        if (n > kDioMax) {
            return std::nullopt;
        }
        if (name.back() == 'P') {
            return kDioP0 + n;
        }
        if (name.back() == 'N') {
            return kDioN0 + n;
        }
    }
    return std::nullopt;
}

auto makeDio(const board::Context& ctx) -> Dio {
    Dio d{ToolSpec("dio", "Digital pins, LEDs and the slow analog inputs and outputs: read, set, pulse, wait, watch."), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {},
          {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = d.spec;
    board::applyModel(spec, ctx);
    spec.description(
        "The pins keep their state after dio ends. Names as in SCPI: DIO0_P, DIO3_N, LED5 (any case), AIN0, AOUT1. "
        "DIO0_P is also the external trigger input of the acquisition. The tool ends with E_BUSY while a web application, the "
        "SCPI server, the streaming server, the logic analyzer or another lease holds the board. pulse, wait and watch time "
        "in software: about 0.1-1 ms.");

    const auto pins = digitalPins(ctx);
    const auto ains = analogInputs(ctx);
    const auto aouts = analogOutputs(ctx);

    spec.action("get").alias("--get").isDefault().variadicArg("pin", Type::Enum, "Pins to read (all by default)").argChoices(pins).help(
        "Read the level and the direction of digital pins and LEDs");
    spec.action("set").alias("--set").kind(Kind::Configure).variadicArg("pin", Type::KeyValue, "PIN=0|1: the pin becomes an output").argChoices(pins).help(
        "Drive digital pins and LEDs");
    spec.action("dir").alias("--dir").kind(Kind::Configure).variadicArg("pin", Type::KeyValue, "PIN=in|out").argChoices(pins).help(
        "Set the direction of digital pins");
    spec.action("reset").alias("--reset").kind(Kind::Configure).noOptions().help("Every digital pin an input, every LED off (rp_DpinReset)");
    spec.action("pulse").alias("--pulse").kind(Kind::Configure).arg("pin", Type::Enum, "The pin to pulse").argChoices(pins)
        .option("width").option("count").option("period").option("active")
        .help("Pulse an output: --width at the --active level, --count times every --period; it ends at the idle level");
    spec.action("wait").alias("--wait").arg("pin", Type::KeyValue, "PIN=0|1: the level to wait for on an input").argChoices(pins).option("timeout").help(
        "Wait until a pin has the level (E_TIMEOUT after --timeout)");
    spec.action("watch").alias("--watch").variadicArg("pin", Type::Enum, "Pins to watch (every DIO by default)").argChoices(pins).option("duration")
        .help("Record the changes of pins with their time for --duration");
    spec.action("ain").alias("--ain").variadicArg("input", Type::Enum, "Inputs to read (all by default)").argChoices(ains).help("Read the slow analog inputs");
    spec.action("aout").alias("--aout").kind(Kind::Configure).variadicArg("output", Type::KeyValue, "AOUTn=VOLTS; none: read them").argChoices(aouts).help(
        "Set the slow analog outputs, or read what they are set to");

    spec.option("width").type(Type::Duration).range(Range{1e-6, 3600}).def(std::string("10ms")).help("Length of a pulse");
    spec.option("count").type(Type::UInt).range(Range{1, 1000000}).def(uint64_t(1)).help("Pulses");
    spec.option("period").type(Type::Duration).range(Range{2e-6, 3600}).help("From the start of a pulse to the next (default twice --width)");
    spec.option("active").type(Type::Enum).choices({"high", "low"}).def(std::string("high")).help("The level of a pulse; the pin idles at the other one");
    spec.option("duration").type(Type::Duration).range(Range{1e-3, 3600}).def(std::string("1s")).help("How long to watch");
    spec.addTimeoutOption("10s");

    declarePins(spec, "get", d.get);
    declarePins(spec, "set", d.set);
    declarePins(spec, "dir", d.dir);
    declarePins(spec, "reset", d.reset);
    const auto f = [&](const char* path, FieldType type, const char* help, const char* action) { return spec.field(path, type, help).action(action); };
    d.pulsePin = f("pin", FieldType::String, "The pulsed pin", "pulse");
    d.pulseActive = f("active", FieldType::String, "high or low", "pulse");
    d.pulseCount = f("count", FieldType::UInt, "Pulses given", "pulse");
    d.pulseWidthS = f("width_s", FieldType::Float, "Length of a pulse", "pulse").unit("s");
    d.pulsePeriodS = f("period_s", FieldType::Float, "Period of the pulses", "pulse").unit("s");
    d.pulseTookS = f("took_s", FieldType::Float, "From the first edge to the last", "pulse").unit("s");
    d.waitPin = f("pin", FieldType::String, "The pin", "wait");
    d.waitLevel = f("level", FieldType::UInt, "The level it reached", "wait");
    d.waitWaitedS = f("waited_s", FieldType::Float, "How long it took", "wait").unit("s");
    d.watchDurationS = f("duration_s", FieldType::Float, "How long the pins were watched", "watch").unit("s");
    d.watchPolls = f("polls", FieldType::UInt, "Readings of the pins", "watch");
    d.watchStartName = f("start[].name", FieldType::String, "A watched pin", "watch");
    d.watchStartLevel = f("start[].level", FieldType::UInt, "Its level at the start", "watch");
    d.watchChangeTimeS = f("changes[].time_s", FieldType::Float, "When it changed, from the start", "watch").unit("s");
    d.watchChangeName = f("changes[].name", FieldType::String, "The pin", "watch");
    d.watchChangeLevel = f("changes[].level", FieldType::UInt, "Its new level", "watch");
    d.watchTruncated = f("truncated", FieldType::Bool, "More than 10000 changes: the rest is left out", "watch");
    d.ainName = f("inputs[].name", FieldType::String, "AIN0 ..", "ain");
    d.ainValueV = f("inputs[].value_v", FieldType::Float, "Voltage", "ain").unit("V");
    d.ainRaw = f("inputs[].raw", FieldType::UInt, "Converter code", "ain");
    d.aoutName = f("outputs[].name", FieldType::String, "AOUT0 ..", "aout");
    d.aoutValueV = f("outputs[].value_v", FieldType::Float, "Voltage it is set to", "aout").unit("V");
    d.aoutRaw = f("outputs[].raw", FieldType::UInt, "Converter code", "aout");
    d.aoutMinV = f("outputs[].min_v", FieldType::Float, "Lowest voltage of the output", "aout").unit("V");
    d.aoutMaxV = f("outputs[].max_v", FieldType::Float, "Highest voltage of the output", "aout").unit("V");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Timeout, rp::cli::Exit::Hw, rp::cli::Exit::Interrupted});
    spec.example({"--json", "Every digital pin and LED: level and direction", false});
    spec.example({"--set DIO0_N=1 LED1=1", "Drive DIO0_N high and turn LED1 on", false});
    spec.example({"--pulse DIO2_N --width 5ms --count 3 --period 20ms", "Three 5 ms pulses, 20 ms apart", false});
    spec.example({"--wait DIO0_P=1 --timeout 5s --json", "Wait at most 5 s for DIO0_P to go high", false});
    spec.example({"--watch DIO0_P DIO1_P --duration 2s --json", "The changes of two inputs over 2 s", false});
    spec.example({"--ain --json", "The slow analog inputs", false});
    spec.example({"--aout AOUT0=0.5 AOUT1=1.2", "Set two slow analog outputs", false});
    spec.addStandardOptions();
    return d;
}

}  // namespace diotool
