/**
 * @brief The option table of the profiles tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "profiles_spec.h"

#include <cstdint>

namespace profiles {

using rp::cli::Kind;
using rp::cli::ToolSpec;
using rp::cli::Type;

auto legacyKeys() -> const std::vector<LegacyKey>& {
    static const std::vector<LegacyKey> keys = {
        {"osc_rate", "board.oscillator_hz"},
        {"fast_adc_bits", "fast_adc.bits"},
        {"fast_adc_fs", "fast_adc.full_scale_v"},
        {"fast_dac_fs", "fast_dac.full_scale_v"},
        {"is_dac_50ohm", "fast_dac.load_50ohm"},
        {"is_daisy_clock_sync", "features.daisy_clock_sync"},
        {"gpio_n", "gpio.n"},
        {"gpio_p", "gpio.p"},
        {"e3", "e3.present"},
        {"e3_gpio", "e3.high_speed_gpio"},
        {"e3_qspi", "e3.qspi_emmc"},
    };
    return keys;
}

auto legacyKeyNames() -> std::vector<std::string> {
    std::vector<std::string> names;
    for (const auto& k : legacyKeys()) {
        names.emplace_back(k.key);
    }
    return names;
}

auto userKeys() -> const std::vector<std::string>& {
    static const std::vector<std::string> keys = {"fast_adc_rate", "fast_dac_rate", "spec_max_rate", "adc_low_pass", "dac_low_pass", "gen_min_speed", "gen_max_speed"};
    return keys;
}

auto makeSpec() -> ToolSpec {
    ToolSpec spec("profiles", "Show the hardware profile of the board and the values the user can override.");
    spec.description(
        "The text output of -f, -i, -n, -c, -v and -p is read by the scripts of the OS and stays as it is. "
        "With --json the profile (no action, or -p) or the result of an action comes as one JSON line.");

    spec.action("print").alias("-p").alias("--print").help("Show the current profile (the default with --json)");
    spec.action("print_all").alias("-pa").alias("--print-all").help("Show the profiles of all board models (no JSON form)");
    spec.action("fpga").alias("-f").alias("--fpga").help("Print the FPGA configuration name of the board (the directory of its bitstreams)");
    spec.action("name").alias("-n").alias("--name").help("Print the model name");
    spec.action("id").alias("-i").alias("--id").help("Print the model id");
    spec.action("check").alias("-c").alias("--check").help("Check the model in the EEPROM: 1 valid, 0 not");
    spec.action("value").alias("-v").alias("--value").arg("key", Type::Enum, "Profile key").argChoices(legacyKeyNames()).help("Print one value of the profile");
    spec.action("write")
        .alias("-w")
        .alias("--write")
        .arg("key", Type::Enum, "User-defined key")
        .argChoices(userKeys())
        .arg("value", Type::Int, "The value: a rate or a filter frequency in Hz")
        .argRange({1, 2147483647})
        .kind(Kind::Destructive)
        .help("Write a user-defined value for this board model (/etc/redpitaya, needs root)");
    spec.action("remove")
        .alias("-r")
        .alias("--remove")
        .arg("key", Type::Enum, "User-defined key")
        .argChoices(userKeys())
        .kind(Kind::Destructive)
        .help("Remove a user-defined value: the profile default applies again");
    spec.action("table")
        .alias("-t")
        .alias("--table")
        .arg("keys", Type::String, "Keys or parts of keys, comma-separated; all: every key")
        .help("Print a table of the keys for all board models (no JSON form)");
    spec.addStandardOptions();
    return spec;
}

}  // namespace profiles
