/**
 * @brief The option table of the named form of lcr.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "lcr_spec.h"

#include <algorithm>
#include <cstring>

namespace lcrtool {

using rp::cli::FieldType;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;

auto isNamedForm(int argc, char** argv) -> bool {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strncmp(argv[i], "--", 2) == 0) {
            return true;
        }
    }
    return false;
}

auto shuntChoices() -> const std::vector<std::string>& {
    static const std::vector<std::string> c = {"auto", "10", "100", "1k", "10k", "100k", "1M"};
    return c;
}

auto shuntIndex(const std::string& choice) -> int {
    const auto& c = shuntChoices();
    const auto it = std::find(c.begin(), c.end(), choice);
    return it == c.end() ? -1 : static_cast<int>(it - c.begin()) - 1;
}

auto shuntOhm(int index) -> double {
    // G_SHUNT_TABLE of lcr_hw.cpp: the 1 MOhm position is 1.3 MOhm on the module
    static const double table[] = {10, 1e2, 1e3, 1e4, 1e5, 1.3e6};
    return index >= 0 && index <= 5 ? table[index] : 0;
}

auto modelSupported(const board::Context& ctx, std::string* why) -> bool {
    if (!ctx.available()) {
        return true;  // not known: the body says why
    }
    const auto& f = ctx.facts();
    std::string reason;
    if (!f.dacPresent) {
        reason = f.modelName + " has no outputs";
    } else if (f.adcChannels < 2) {
        reason = f.modelName + " has less than two inputs";
    } else {
        const auto e = board::modelEnumName(f.modelId);
        if (e == "STEM_250_12_v1_0" || e == "STEM_250_12_v1_1") {
            reason = "the LCR extension module does not work with " + f.modelName + " (librpapp_lcr refuses it)";
        }
    }
    if (why != nullptr) {
        *why = reason;
    }
    return reason.empty();
}

auto makeLcr(const board::Context& ctx) -> Lcr {
    Lcr l{ToolSpec("lcr", "LCR meter: impedance of the device on the LCR extension module at one frequency (|Z|, phase, L, C, R, Q, D)."),
          {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = l.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("lcr --freq FREQ [--shunt auto|10|100|1k|10k|100k|1M] [OPTIONS]\n       lcr --set-shunt 10|100|1k|10k|100k|1M\n       lcr FREQ R_SHUNT [-v]\n       lcr -s SHUNT_INDEX");
    spec.description(
        "Needs the LCR extension module (its I2C expander at 0x20 on /dev/i2c-0 selects the shunt): without it E_HW. "
        "Output 1 drives a sine of 0.5 V through the device and the shunt, IN1 and IN2 measure across them; the inputs are "
        "DC coupled where the model has the setting. With --shunt auto the meter changes the shunt until it stays the same "
        "for 0.5 s (within --timeout), with a fixed shunt it measures after 0.5 s. The open/short correction files of the LCR "
        "application are used when both exist. Both outputs are off afterwards. "
        "The positional form of the old tool works as before, by the old code; an argument that starts with -- selects the "
        "named form. The named form ends with E_BUSY while a web application, a server, another tool on the fast ADC or DAC "
        "or another lease holds the board.");
    std::string why;
    if (!modelSupported(ctx, &why)) {
        spec.description(spec.descriptionText() + " On this board model every call ends with E_UNSUPPORTED: " + why + ".");
    }
    std::optional<Range> freq = Range{1, 1e6};
    if (const auto g = board::genFrequency(ctx)) {
        freq->max = std::min(freq->max, g->max);
    }
    spec.option("freq").group("Measurement").type(Type::UInt).unit("Hz").range(freq).help("Frequency of the measurement (whole Hz); needed unless --set-shunt");
    spec.option("shunt").group("Measurement").type(Type::Enum).choices(shuntChoices()).def(std::string("auto"))
        .help("Shunt resistor of the module, Ohm; auto: the meter chooses it");
    spec.option("set_shunt").alias("--set-shunt").group("Module").type(Type::Enum)
        .choices(std::vector<std::string>(shuntChoices().begin() + 1, shuntChoices().end()))
        .kind(rp::cli::Kind::Configure).conflictsWith("freq").conflictsWith("shunt")
        .help("Only select the shunt relay of the module and end, no measurement (as the old lcr -s N)");
    spec.addTimeoutOption("10s");

    const auto f = [&](const char* name, FieldType type, const char* help) { return spec.field(name, type, help); };
    l.frequencyHz = f("frequency_hz", FieldType::UInt, "Frequency; null with --set-shunt").unit("Hz").nullable();
    l.shuntOhm = f("shunt_ohm", FieldType::Float, "Shunt in use (the 1M position is 1.3 MOhm)").unit("Ohm");
    l.shuntAuto = f("shunt_auto", FieldType::Bool, "The meter chose the shunt");
    l.correction = f("correction", FieldType::Bool, "The open/short correction files of the LCR application were there (both); null with --set-shunt").nullable();
    const auto v = [&](const char* name, const char* help, const char* unit) {
        auto d = spec.field(name, FieldType::Float, std::string(help) + "; null if not a number");
        if (unit[0] != '\0') {
            d.unit(unit);
        }
        d.nullable();
        return d.ref();
    };
    l.zOhm = v("z_ohm", "|Z|", "Ohm");
    l.phaseDeg = v("phase_deg", "Phase of Z", "deg");
    l.lsH = v("ls_h", "Series inductance", "H");
    l.csF = v("cs_f", "Series capacitance", "F");
    l.rsOhm = v("rs_ohm", "Series resistance", "Ohm");
    l.lpH = v("lp_h", "Parallel inductance", "H");
    l.cpF = v("cp_f", "Parallel capacitance", "F");
    l.rpOhm = v("rp_ohm", "Parallel resistance", "Ohm");
    l.q = v("q", "Quality factor", "");
    l.d = v("d", "Dissipation factor", "");
    l.xsOhm = v("xs_ohm", "Series reactance (the old text calls it Xs [H])", "Ohm");
    l.gpS = v("gp_siemens", "Parallel conductance", "S");
    l.bpS = v("bp_siemens", "Parallel susceptance", "S");
    l.yAbsS = v("y_abs_siemens", "|Y|", "S");
    l.phaseYDeg = v("phase_y_deg", "Phase of Y (-phase of Z)", "deg");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Timeout, rp::cli::Exit::Hw, rp::cli::Exit::Unsupported, rp::cli::Exit::Interrupted});
    if (modelSupported(ctx)) {
        spec.example({"--freq 1k --json", "One measurement at 1 kHz, the shunt chosen by the meter", true});
        spec.example({"--freq 100k --shunt 100 --json", "At 100 kHz with the 100 Ohm shunt", true});
        spec.example({"--set-shunt 1k --json", "Only switch the module to the 1 kOhm shunt", true});
    }
    spec.addStandardOptions();
    return l;
}

}  // namespace lcrtool
