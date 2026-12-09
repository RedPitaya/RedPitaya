/**
 * @brief The option table of daisy_tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "daisy_spec.h"

#include <cstring>
#include <string>
#include <vector>

namespace daisytool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;

namespace {
constexpr double kDebounceMask = 0xFFFFF;  // DEBAUNCER_MASK / GEN_DEBAUNCER_MASK of librp
}

auto debounceRange(const board::Context& ctx, bool dac) -> std::optional<Range> {
    if (!ctx.available()) {
        return std::nullopt;
    }
    const auto& f = ctx.facts();
    const uint32_t rate = dac ? (f.dacPresent ? f.dacRateHz : 0) : f.adcRateHz;
    if (rate == 0) {
        return std::nullopt;
    }
    return Range{0, kDebounceMask / rate};
}

auto isNamedForm(int argc, char** argv) -> bool {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strncmp(argv[i], "--", 2) == 0 && argv[i][2] != 0) {
            return true;
        }
    }
    return false;
}

auto makeDaisy(const board::Context& ctx) -> Daisy {
    Daisy d{ToolSpec("daisy_tool", "The daisy chain (SATA) connectors and the trigger output: trigger and clock sync, DIO0_N trigger output, debouncers."), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = d.spec;
    board::applyModel(spec, ctx);
    spec.usageLine(
        "daisy_tool [--trig-sync on|off] [--clock-sync on|off] [--trigger-out off|adc|dac] [--adc-debounce TIME] [--dac-debounce TIME] [--json]\n"
        "       daisy_tool -e[=On|=Off] | -c[=On|=Off] | -o[=On|=Off] | -t[=ADC|=DAC] | -a[US] | -g[US] [-d]   (the old form)");
    spec.description(
        "Without options the settings are read; each option changes one setting, and the settings after the change are "
        "returned. The settings stay after the tool ends (FPGA registers, not reset). The old form (-e, -c, -o, -t, -a, -g, "
        "-d) works as before, by the old code; an argument that starts with -- selects the named form. The named form needs "
        "the v0.94 image and ends with E_BUSY while a web application, the SCPI or streaming server or another lease holds "
        "the board; a change takes the fast_adc and fast_dac locks it touches. Clock sync only on models that have it "
        "(E_UNSUPPORTED on the others).");

    const auto o = [&](const char* name, const char* form) -> rp::cli::OptionSpec& { return spec.option(name).alias(form).kind(Kind::Configure).group("Settings"); };
    o("trig_sync", "--trig-sync").type(Type::Enum).choices({"on", "off"}).help("Share the external trigger over the daisy chain connectors (old -e)");
    o("clock_sync", "--clock-sync").type(Type::Enum).choices({"on", "off"}).help("Clock over the daisy chain connectors, transmit and receive (old -c; models with daisy clock sync)");
    std::vector<std::string> outs = {"off", "adc"};
    if (!ctx.available() || ctx.facts().dacPresent) {
        outs.push_back("dac");
    }
    o("trigger_out", "--trigger-out").type(Type::Enum).choices(outs).help(
        "What DIO0_N gives out: the trigger of the acquisition (adc), of the generator (dac), or nothing (off) (old -o and -t)");
    o("adc_debounce", "--adc-debounce").type(Type::Duration).range(debounceRange(ctx, false)).help(
        "Debouncer of the external trigger of the acquisition, e.g. 2.2us (old -a, in us; a bare number is seconds here)");
    o("dac_debounce", "--dac-debounce").type(Type::Duration).range(debounceRange(ctx, true)).help(
        "Debouncer of the external trigger of the generator, e.g. 500us (old -g; models with a DAC)");

    d.trigSync = spec.field("trig_sync", FieldType::Bool, "The external trigger is shared over the daisy chain");
    d.clockSync = spec.field("clock_sync", FieldType::Bool, "The clock goes over the daisy chain; null on a model without it").nullable();
    d.triggerOut = spec.field("trigger_out", FieldType::String, "What DIO0_N gives out: off, adc or dac");
    d.triggerOutSource = spec.field("trigger_out_source", FieldType::String, "The source selected for DIO0_N (also while off): adc or dac; null if unknown").nullable();
    d.adcDebounceS = spec.field("adc_debounce_s", FieldType::Float, "Debouncer of the acquisition trigger").unit("s");
    d.dacDebounceS = spec.field("dac_debounce_s", FieldType::Float, "Debouncer of the generator trigger; null without a DAC").unit("s").nullable();
    d.regExtTrigger = spec.field("registers.ext_trigger", FieldType::UInt,
                                 "Housekeeping 0x1000 as read, reserved bits included: bit 0 trig sync, bit 1 DIO0_N trigger output, bit 2 source (1 = dac)");
    d.regAdcDebounce = spec.field("registers.adc_debounce", FieldType::UInt, "Debouncer register of the acquisition as read (20 bit), ADC clocks");
    d.regDacDebounce = spec.field("registers.dac_debounce", FieldType::UInt, "Debouncer register of the generator as read (20 bit), DAC clocks; null without a DAC").nullable();
    d.regClockTx = spec.field("registers.clock_sync_tx", FieldType::Bool, "Daisy chain clock transmitter enable bit; null on a model without clock sync").nullable();
    d.regClockRx = spec.field("registers.clock_sync_rx", FieldType::Bool, "Daisy chain clock receiver enable bit; null on a model without clock sync").nullable();
    d.changed = spec.field("changed[]", FieldType::String, "The options this call set, in the order they were applied");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported});
    spec.example({"--json", "The settings of the daisy chain and the trigger output", true});
    spec.example({"--trig-sync on --trigger-out adc --adc-debounce 2.2us", "As daisy_tool -e=On -o=On -t=ADC -a2.2", true});
    spec.example({"--trigger-out off --json", "DIO0_N no longer gives out a trigger", true});
    spec.example({"--clock-sync on", "The clock over the daisy chain (a model that has it, cables connected)", false});
    spec.addStandardOptions();
    return d;
}

}  // namespace daisytool
