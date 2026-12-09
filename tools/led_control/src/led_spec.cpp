/**
 * @brief The option table of led_control.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "led_spec.h"

#include <cstring>

namespace ledtool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::ToolSpec;
using rp::cli::Type;

namespace {

auto declareLeds(ToolSpec& spec, const char* action, LedFields& f) -> void {
    f.name = spec.field("leds[].name", FieldType::String, "MMC (LED8, yellow), HB (LED9, red) or ETH (the Ethernet connector)").action(action);
    f.enabled = spec.field("leds[].enabled", FieldType::Bool,
                           "The LED shows its function (SD card activity, heartbeat, link and activity); false: it stays dark")
                    .action(action);
}

}  // namespace

auto ledNames() -> const std::vector<std::string>& {
    static const std::vector<std::string> names = {"MMC", "HB", "ETH"};
    return names;
}

auto isNamedForm(int argc, char** argv) -> bool {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strncmp(argv[i], "--", 2) == 0 && argv[i][2] != 0) {
            return true;
        }
    }
    return false;
}

auto makeLedControl() -> LedControl {
    LedControl l{ToolSpec("led_control", "The system LEDs: SD card activity (MMC), heartbeat (HB), Ethernet connector (ETH): read, turn on or off."), {}, {}};
    ToolSpec& spec = l.spec;
    spec.usageLine(
        "led_control [--get [LED...] | --set LED=on|off... [--force]] [--json]\n"
        "       led_control -y[=On|=Off] | -r[=On|=Off] [-f] | -e[=On|=Off] | -z   (the old form)");
    spec.description(
        "Every board model has the same three LEDs; the user LEDs LED0..LED7 are set with dio. An LED that is on shows its "
        "function (SD card activity, heartbeat, Ethernet link and activity); off, it stays dark until it is turned on again or "
        "the board reboots. The old form (-y, -r, -e with =On or =Off, -z, -f) works as before, by the old code: its output "
        "and exit codes do not change (the OS, the web server and the production scripts read them). An argument that starts "
        "with -- selects the named form. On a board with the E3 extension module connected, turning HB off reboots the board "
        "(the module resets it when the heartbeat stops): refused without --force.");

    spec.action("get").alias("--get").isDefault().noOptions().variadicArg("led", Type::Enum, "LEDs to read (all by default)").argChoices(ledNames()).help(
        "Read the LEDs: on (showing their function) or off");
    spec.action("set")
        .alias("--set")
        .kind(Kind::Configure)
        .variadicArg("led", Type::KeyValue, "LED=on|off (also 1|0)")
        .argChoices(ledNames())
        .option("force")
        .help("Turn LEDs on or off; the state after the change is returned");
    spec.option("force")
        .kind(Kind::Destructive)
        .help("Turn HB off also with the E3 extension module connected: the module then reboots the board (old -f)");

    declareLeds(spec, "get", l.get);
    declareLeds(spec, "set", l.set);

    // E_BUSY: another owner's lease, or dio holds the DIO block; E_HW: an LED could not be read or set
    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Hw});
    spec.example({"--json", "Every LED: on or off", true});
    spec.example({"--get HB", "Is the heartbeat LED on", true});
    spec.example({"--set MMC=off HB=off ETH=off", "Every LED dark (as led_control -y=Off -r=Off -e=Off)", true});
    spec.example({"--set ETH=on --json", "The LEDs of the Ethernet connector on again", true});
    spec.addStandardOptions();
    return l;
}

}  // namespace ledtool
