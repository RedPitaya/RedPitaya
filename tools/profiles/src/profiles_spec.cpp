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

namespace {

using rp::cli::FieldType;

auto declareFields(ToolSpec& spec, ProfileFields& f) -> void {
    // the profile: a getter that fails leaves its field null
    const auto p = [&](const char* path, FieldType type, const char* help, const char* unit = "") -> FieldRef {
        auto d = spec.field(path, type, help).action("print").nullable();
        if (*unit != 0) {
            d.unit(unit);
        }
        return d;
    };
    f.modelId = spec.field("board.model_id", FieldType::Int, "Model id (the enum of the hardware profiles)").action("print");
    f.name = p("board.name", FieldType::String, "Model name");
    f.eepromModel = p("board.eeprom_model", FieldType::String, "Model as written in the EEPROM");
    f.eepromValid = p("board.eeprom_valid", FieldType::Bool, "The model in the EEPROM is a known one");
    f.mac = p("board.mac", FieldType::String, "Ethernet MAC address from the EEPROM");
    f.zynq = p("board.zynq", FieldType::String, "Zynq device: Z7010 or Z7020");
    f.ramMb = p("board.ram_mb", FieldType::UInt, "DDR memory", "MB");
    f.oscillatorHz = p("board.oscillator_hz", FieldType::UInt, "Oscillator frequency", "Hz");
    f.fpgaVersion = p("fpga.version", FieldType::String, "FPGA configuration name (the directory of the bitstreams)");
    f.dtsVersion = p("fpga.dts_version", FieldType::String, "Device tree name of the FPGA configuration");

    f.adcChannels = p("fast_adc.channels", FieldType::UInt, "Fast ADC channels");
    f.adcRate = p("fast_adc.rate_hz", FieldType::UInt, "Fast ADC sample rate", "Hz");
    f.adcBits = p("fast_adc.bits", FieldType::UInt, "Fast ADC resolution", "bit");
    f.adcSigned = p("fast_adc.signed", FieldType::Bool, "Fast ADC codes are signed");
    f.adcFullScale = p("fast_adc.full_scale_v", FieldType::Float, "Fast ADC full scale", "V");
    f.adcSpectrumRate = p("fast_adc.spectrum_rate_hz", FieldType::UInt, "Sample rate of the spectrum analyzer", "Hz");
    f.adcLowPass = p("fast_adc.low_pass_hz", FieldType::UInt, "Fast ADC low-pass filter", "Hz");
    f.adcGainLv = p("fast_adc.gain[].lv", FieldType::Float, "Input divider of the 1:1 (LV) mode, per channel");
    f.adcGainHv = p("fast_adc.gain[].hv", FieldType::Float, "Input divider of the 1:20 (HV) mode, per channel");
    f.adcLvHv = p("fast_adc.lv_hv", FieldType::Bool, "LV/HV input modes");
    f.adcAcDc = p("fast_adc.ac_dc", FieldType::Bool, "AC/DC input coupling");
    f.adcFilter = p("fast_adc.filter", FieldType::Bool, "Equalization/shaping filter in the FPGA");
    f.adcSplitTrigger = p("fast_adc.split_trigger", FieldType::Bool, "A trigger per channel");
    f.adc16bit = p("fast_adc.mode_16bit", FieldType::Bool, "16 bit mode");
    f.adcCalibInFpga = p("fast_adc.calib_in_fpga", FieldType::Bool, "Calibration applied in the FPGA");

    f.dacChannels = p("fast_dac.channels", FieldType::UInt, "Fast DAC channels");
    f.dacRate = p("fast_dac.rate_hz", FieldType::UInt, "Fast DAC sample rate", "Hz");
    f.dacBits = p("fast_dac.bits", FieldType::UInt, "Fast DAC resolution", "bit");
    f.dacSigned = p("fast_dac.signed", FieldType::Bool, "Fast DAC codes are signed");
    f.dacFullScale = p("fast_dac.full_scale_v", FieldType::Float, "Fast DAC full scale", "V");
    f.dacOutFullScale = p("fast_dac.out_full_scale_v[]", FieldType::Float, "Output full scale per channel, without the x5 gain", "V");
    f.dacLowPass = p("fast_dac.low_pass_hz", FieldType::UInt, "Fast DAC low-pass filter", "Hz");
    f.dacGenMin = p("fast_dac.gen_min_hz", FieldType::UInt, "Lowest generator frequency", "Hz");
    f.dacGenMax = p("fast_dac.gen_max_hz", FieldType::UInt, "Highest generator frequency", "Hz");
    f.dacGainX5 = p("fast_dac.gain_x5", FieldType::Bool, "x1/x5 output gain");
    f.dacLoad50 = p("fast_dac.load_50ohm", FieldType::Bool, "Hi-Z/50 Ohm load setting");
    f.dacTempProtection = p("fast_dac.temp_protection", FieldType::Bool, "Output temperature protection");

    f.slowAdcBits = p("slow_adc[].bits", FieldType::UInt, "Slow ADC resolution per channel", "bit");
    f.slowAdcSigned = p("slow_adc[].signed", FieldType::Bool, "Slow ADC codes are signed");
    f.slowAdcFullScale = p("slow_adc[].full_scale_v", FieldType::Float, "Slow ADC full scale", "V");
    f.slowDacBits = p("slow_dac[].bits", FieldType::UInt, "Slow DAC resolution per channel", "bit");
    f.slowDacSigned = p("slow_dac[].signed", FieldType::Bool, "Slow DAC codes are signed");
    f.slowDacFullScale = p("slow_dac[].full_scale_v", FieldType::Float, "Slow DAC full scale", "V");

    f.extLevel = p("ext_trigger.level_adjustable", FieldType::Bool, "External trigger level can be set");
    f.extFullScale = p("ext_trigger.full_scale_v", FieldType::Float, "External trigger level full scale", "V");
    f.extSigned = p("ext_trigger.signed", FieldType::Bool, "External trigger level is signed");
    f.gpioN = p("gpio.n", FieldType::UInt, "DIO_N lines");
    f.gpioP = p("gpio.p", FieldType::UInt, "DIO_P lines");
    f.e3Present = p("e3.present", FieldType::Bool, "E3 connector");
    f.e3HsGpio = p("e3.high_speed_gpio", FieldType::Bool, "High-speed GPIO on E3");
    f.e3HsRate = p("e3.high_speed_gpio_rate_hz", FieldType::UInt, "Rate of the high-speed GPIO", "Hz");
    f.e3Qspi = p("e3.qspi_emmc", FieldType::Bool, "QSPI/eMMC on E3");
    f.daisy = p("features.daisy_clock_sync", FieldType::Bool, "Clock synchronization over the daisy chain (SATA)");
    f.pll = p("features.pll_control", FieldType::Bool, "PLL control");
    f.attenuator = p("features.attenuator_controller", FieldType::Bool, "Attenuator controller");
    f.dma094 = p("features.dma_v0_94", FieldType::Bool, "DMA in the v0.94 FPGA");
    f.xstreaming = p("features.xstreaming", FieldType::Bool, "X-channel streaming");
    f.fastCalibration = p("features.fast_calibration", FieldType::Bool, "Calibration logic in the FPGA");
    for (const auto& key : userKeys()) {
        const std::string base = "user_defined." + key;
        ProfileFields::User u;
        u.def = spec.field(base + ".default_hz", FieldType::UInt, "Default of the profile").unit("Hz").action("print").nullable();
        u.overridden = spec.field(base + ".overridden", FieldType::Bool, "Set by the user (/etc/redpitaya)").action("print");
        u.value = spec.field(base + ".value_hz", FieldType::UInt, "The value the board uses").unit("Hz").action("print").nullable();
        f.user.emplace_back(key, u);
    }

    // the other actions
    f.fpga = spec.field("fpga", FieldType::String, "FPGA configuration name").action("fpga");
    f.modelName = spec.field("name", FieldType::String, "Model name").action("name");
    f.modelIdOnly = spec.field("model_id", FieldType::Int, "Model id").action("id");
    f.checkValid = spec.field("eeprom_valid", FieldType::Bool, "The model in the EEPROM is a known one").action("check");
    f.valueKey = spec.field("key", FieldType::String, "The key of -v").action("value");
    f.valueValue = spec.field("value", FieldType::Any, "The value of the key (number or bool)").action("value");
    // --status
    auto& st = f.status;
    const auto sf = [&](const char* path, FieldType type, const char* help) { return spec.field(path, type, help).action("status"); };
    st.image = sf("fpga.image", FieldType::String, "The loaded FPGA image (/tmp/loaded_fpga.inf); null: none").nullable();
    st.base = sf("fpga.base", FieldType::String, "The image it is made from (v0.94 for v0.94_custom)").nullable();
    st.md5 = sf("fpga.md5", FieldType::String, "md5 of the image of the last overlay.sh").nullable();
    st.loadedAt = sf("fpga.loaded_at", FieldType::String, "When overlay.sh loaded it").nullable();
    st.custom = sf("fpga.custom", FieldType::Bool, "A file of the user (overlay.sh NAME FILE)");
    st.applied = sf("fpga.applied", FieldType::Bool, "The overlay is applied");
    st.webRunning = sf("web_app.running", FieldType::Bool, "A web application runs (port 9002)");
    st.webId = sf("web_app.id", FieldType::String, "Its id (scopegenpro); null when not known").nullable();
    st.webTitle = sf("web_app.title", FieldType::String, "Its title").nullable();
    st.webSince = sf("web_app.since", FieldType::Int, "When it started (unix time)").nullable();
    st.scpi = sf("services.scpi", FieldType::Bool, "The SCPI server runs (port 5000)");
    st.streaming = sf("services.streaming", FieldType::Bool, "The streaming server runs (ports 18900-18903)");
    st.leaseOwner = sf("lease.owner", FieldType::String, "Who holds the lease of the board").nullable();
    st.leaseClient = sf("lease.client", FieldType::String, "The MCP client of the owner").nullable();
    st.leasePurpose = sf("lease.purpose", FieldType::String, "What the board is leased for").nullable();
    st.leaseSince = sf("lease.since", FieldType::Int, "When it was taken (unix time)").nullable();
    st.leaseUntil = sf("lease.until", FieldType::Int, "When it ends (unix time)").nullable();
    st.leaseActive = sf("lease.active", FieldType::Bool, "It has not ended").nullable();
    st.leaseRemainingS = sf("lease.remaining_s", FieldType::Int, "Seconds left").unit("s").nullable();
    st.leaseYours = sf("lease.yours", FieldType::Bool, "RP_LEASE_TOKEN is its token");
    st.locks = sf("locks", FieldType::Any, "Subsystems other tools hold: [{subsystem, tool, pid, since, args, message}]");
    st.free = sf("free", FieldType::Bool, "Nothing stops a tool that needs the v0.94 image (acquire, generate)");
    st.holders = sf("holders", FieldType::Any, "What stops it, the first one first: [{holder, message, remedy, ...}] as in E_BUSY");

    for (auto* state : {&f.write, &f.remove}) {
        const char* action = state == &f.write ? "write" : "remove";
        state->key = spec.field("key", FieldType::String, "The user-defined key").action(action);
        state->value = spec.field("value_hz", FieldType::UInt, "The value the board uses now").unit("Hz").action(action).nullable();
        state->def = spec.field("default_hz", FieldType::UInt, "Default of the profile").unit("Hz").action(action).nullable();
        state->overridden = spec.field("overridden", FieldType::Bool, "Set by the user").action(action);
    }
}

}  // namespace

auto makeProfiles() -> Profiles {
    Profiles p{ToolSpec("profiles", "Show the hardware profile of the board and the values the user can override."), {}};
    ToolSpec& spec = p.spec;
    ProfileFields& f = p.fields;
    spec.description(
        "The text output of -f, -i, -n, -c, -v and -p is read by the scripts of the OS and stays as it is. "
        "With --json the profile (no action, or -p) or the result of an action comes as one JSON line. "
        "Exit codes: those of rp-cli with --json; in the text mode a failing -f, -n, -i, -c, -p, -w or -r keeps "
        "the old code of hw-profiles (2..6), a failing -v gives 6.");

    spec.action("print").alias("-p").alias("--print").help("Show the current profile").isDefault(true);
    spec.action("status")
        .alias("--status")
        .help("Show who holds the board: the FPGA image, a web application, the SCPI and streaming servers, the lease, the locks of the tools");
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
    declareFields(spec, f);
    // E_HW: a getter or the write of a user-defined value failed (JSON mode; -v also in the text mode)
    spec.exitCodes({rp::cli::Exit::Hw});
    // runnableOnMock: the example only reads the profile, a mock board can answer it
    spec.example({"--json", "The whole profile of the board as one JSON line", true});
    spec.example({"-v fast_adc_bits --json", "One value of the profile: the bits of the fast ADC", true});
    spec.example({"-f", "The FPGA configuration name, as overlay.sh reads it", true});
    spec.example({"-n", "The model name", true});
    spec.example({"--status --json", "Who holds the board now, and can acquire or generate run", false});
    spec.example({"-c --json", "Is the model in the EEPROM a known one", false});
    spec.example({"-w fast_adc_rate 122880000 --json", "Override the ADC rate of this model (a board with another oscillator; needs root)", false});
    spec.example({"-r fast_adc_rate --json", "Back to the ADC rate of the profile (needs root)", false});
    spec.addStandardOptions();
    return p;
}

}  // namespace profiles
