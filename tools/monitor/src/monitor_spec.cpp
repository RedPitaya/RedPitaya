/**
 * @brief The option table of monitor.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "monitor_spec.h"

#include <cstring>

namespace monitor {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;

auto amsNames() -> const std::vector<std::string>& {
    static const std::vector<std::string> names = {"temp",   "ai0",    "ai1",    "ai2", "ai3", "ai4", "vccpint", "vccpaux",
                                                   "vccbram", "vccint", "vccaux", "vccddr", "ao0", "ao1", "ao2",     "ao3"};
    return names;
}

auto textOnlyActions() -> const std::vector<std::string>& {
    static const std::vector<std::string> actions = {"ams_graph", "print_house", "print_osc", "print_asg", "print_asg_ch1", "print_asg_ch2", "print_ams", "print_daisy"};
    return actions;
}

auto isNewForm(int argc, char** argv) -> bool {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strncmp(argv[i], "--", 2) == 0) {
            return true;
        }
    }
    return false;
}

namespace {

auto declareFields(ToolSpec& spec, MonitorFields& f) -> void {
    const auto field = [&](const char* path, FieldType type, const char* help, const char* action) { return spec.field(path, type, help).action(action); };
    f.amsId = field("channels[].id", FieldType::UInt, "The #ID column of -ams", "ams");
    f.amsName = field("channels[].name", FieldType::String, "temp, ai0..ai4, vccpint, vccpaux, vccbram, vccint, vccaux, vccddr, ao0..ao3", "ams");
    f.amsDescription = field("channels[].description", FieldType::String, "The Desc column of -ams: the name and the nominal value, e.g. VCCDDR(1V5)", "ams");
    f.amsValue = field("channels[].value", FieldType::Float, "The reading in the unit of the channel; null if it could not be read", "ams").nullable();
    f.amsUnit = field("channels[].unit", FieldType::String, "C for temp, V for the others", "ams");
    f.amsRaw = field("channels[].raw", FieldType::UInt, "The converter code; null if it could not be read", "ams").nullable();
    f.amsOk = field("channels[].ok", FieldType::Bool, "The reading succeeded (the ERROR of -ams otherwise)", "ams");

    f.clockHz = field("frequency_hz", FieldType::UInt, "The clock the FPGA counts (the frequency meter of the housekeeping block)", "clock").unit("Hz");

    f.reservedStart = field("start", FieldType::UInt, "First address of the memory reserved for DMA", "reserved");
    f.reservedEnd = field("end", FieldType::UInt, "The address after the last one", "reserved");
    f.reservedSize = field("size_bytes", FieldType::UInt, "Its size", "reserved").unit("B");

    f.fpga = field("fpga", FieldType::String, "FPGA configuration name of the model (the directory of its bitstreams)", "fpga");
    f.dts = field("dts", FieldType::String, "Device tree name of the FPGA configuration", "dts");
    f.modelName = field("name", FieldType::String, "Model name", "name");
    f.modelId = field("model_id", FieldType::Int, "Model id (the enum of the hardware profiles)", "id");

    f.verTool = field("tool", FieldType::String, "VERSION-REVISION of this build of monitor", "versions");
    f.verEcosystem = field("ecosystem", FieldType::String, "Version of the ecosystem (/opt/redpitaya/version.txt)", "versions").nullable();
    f.verEcosystemBuild = field("ecosystem_build", FieldType::String, "Build of the ecosystem", "versions").nullable();
    f.verOs = field("os", FieldType::String, "Version of the OS image (/root/.version)", "versions").nullable();
    f.verFpga = field("fpga", FieldType::String, "FPGA configuration name of the model", "versions").nullable();
    f.verDts = field("dts", FieldType::String, "Device tree name of the FPGA configuration", "versions").nullable();
    f.verModelName = field("model_name", FieldType::String, "Model name", "versions").nullable();
    f.verModelId = field("model_id", FieldType::Int, "Model id", "versions").nullable();

    f.sdacName = field("outputs[].name", FieldType::String, "AOUT0 ..", "sdac");
    f.sdacValueV = field("outputs[].value_v", FieldType::Float, "The voltage it was set to", "sdac").unit("V");

    f.readAddress = field("registers[].address", FieldType::UInt, "Physical address", "read");
    f.readValue = field("registers[].value", FieldType::UInt, "The 32-bit word read there", "read");
    f.writeAddress = field("address", FieldType::UInt, "Physical address", "write");
    f.writeValue = field("value", FieldType::UInt, "The 32-bit word written there", "write");
}

}  // namespace

auto makeMonitor(const board::Context& ctx) -> Monitor {
    Monitor m{ToolSpec("monitor", "Read the analog monitoring (XADC) and the board identity, set the slow DAC, read and write FPGA registers."), {}};
    ToolSpec& spec = m.spec;
    MonitorFields& f = m.fields;
    board::applyModel(spec, ctx);
    spec.description(
        "Every old command line (no argument starting with --) runs the old code unchanged: monitor ADDR, ADDR-COUNT, ADDR VALUE, "
        "ADDR w VALUE, -ams, -ams_graph, -sdac, -c, -f, -d, -n, -i, -ph, -posc, -pasg, -pasg_ch1, -pasg_ch2, -pams, -pdaisy, -r; "
        "the factory test scripts and the OS scripts read their output, and their exit codes stay as they were. "
        "An argument starting with -- selects the new form: the long names of the actions, --read and --write for the "
        "registers, --json, --describe, --help. The old single-dash names work there too (-ams --json). "
        "--read and --write take a 4-byte aligned address and stay inside one 4 KiB page. --write and --sdac stop "
        "with E_BUSY under another owner's lease (RP_LEASE_TOKEN); the FPGA image and the locks are not checked. "
        "The old forms reject odd command lines (usage, exit 1), ADDR-COUNT reads across pages, -sdac rejects a value that is not a number.");

    spec.action("ams").alias("-ams").alias("--ams").isDefault(true).noOptions().help(
        "Read the analog mixed signals: the Zynq temperature, the slow analog inputs, the supply voltages (XADC), the slow analog outputs");
    spec.action("ams_graph").alias("-ams_graph").alias("--ams-graph").noOptions().help("Show the AMS readings as live gauges until Ctrl+C (no JSON form)");
    spec.action("sdac")
        .alias("-sdac")
        .alias("--sdac")
        .kind(Kind::Configure)
        .noOptions()
        .variadicArg("voltage", Type::Float, "AOUT0 [AOUT1 [AOUT2 [AOUT3]]] in V, from AOUT0 on")
        .argRange(board::slowDacRange(ctx, 0))
        .help("Set the slow analog outputs");
    spec.action("clock").alias("-c").alias("--clock").noOptions().help("Measure the clock of the FPGA (Hz)");
    spec.action("fpga").alias("-f").alias("--fpga").noOptions().help("Print the FPGA configuration name of the model");
    spec.action("dts").alias("-d").alias("--dts").noOptions().help("Print the device tree name of the FPGA configuration");
    spec.action("name").alias("-n").alias("--name").noOptions().help("Print the model name");
    spec.action("id").alias("-i").alias("--id").noOptions().help("Print the model id");
    spec.action("versions").alias("--versions").noOptions().help("The versions of the ecosystem, the OS, the FPGA configuration and the model (JSON or text)");
    spec.action("print_house").alias("-ph").alias("--print-house").noOptions().help("Print the registers of the housekeeping block (no JSON form)");
    spec.action("print_osc").alias("-posc").alias("--print-osc").noOptions().help("Print the registers of the oscilloscope (no JSON form)");
    spec.action("print_asg").alias("-pasg").alias("--print-asg").noOptions().help("Print the registers of the arbitrary signal generator (no JSON form)");
    spec.action("print_asg_ch1").alias("-pasg_ch1").alias("--print-asg-ch1").noOptions().help("Print the signal buffer of generator channel 1 (no JSON form)");
    spec.action("print_asg_ch2").alias("-pasg_ch2").alias("--print-asg-ch2").noOptions().help("Print the signal buffer of generator channel 2 (no JSON form)");
    spec.action("print_ams").alias("-pams").alias("--print-ams").noOptions().help("Print the registers of the analog mixed signals block (no JSON form)");
    spec.action("print_daisy").alias("-pdaisy").alias("--print-daisy").noOptions().help("Print the registers of the daisy chain block (no JSON form)");
    spec.action("reserved").alias("-r").alias("--reserved").noOptions().help("Show the memory reserved for DMA");
    spec.action("read")
        .alias("--read")
        .noOptions()
        .arg("address", Type::UInt, "Physical address, 4-byte aligned (0x40000000)")
        .argRange(Range{0, 4294967295.0})
        .optionalArg("count", Type::UInt, "32-bit words from the address on (1 by default), within its 4 KiB page")
        .argRange(Range{1, kMaxReadCount})
        .help("Read 32-bit registers (the old 'monitor ADDR' and 'monitor ADDR-COUNT')");
    spec.action("write")
        .alias("--write")
        .kind(Kind::Destructive)
        .noOptions()
        .arg("address", Type::UInt, "Physical address, 4-byte aligned")
        .argRange(Range{0, 4294967295.0})
        .arg("value", Type::UInt, "The 32-bit word (0x1F or decimal)")
        .argRange(Range{0, 4294967295.0})
        .help("Write a 32-bit register (the old 'monitor ADDR VALUE'); any address of the physical memory, no check");
    declareFields(spec, f);

    // E_HW: librp, hw-profiles or /dev/mem failed
    spec.exitCodes({rp::cli::Exit::Hw, rp::cli::Exit::Busy});
    // runnableOnMock: the unit tests answer them with the fakes of librp and /dev/mem
    spec.example({"--json", "The AMS readings (temperature, supplies, slow analog inputs and outputs) as JSON", true});
    spec.example({"-ams", "The same as the old table (the factory scripts read it)", true});
    spec.example({"--clock --json", "The FPGA clock as measured by the FPGA", true});
    spec.example({"--versions --json", "Ecosystem, OS, FPGA configuration and model", true});
    spec.example({"--read 0x40000000 4 --json", "Four registers of the housekeeping block from its id register on", true});
    spec.example({"--sdac 0.5 1.2", "AOUT0 to 0.5 V and AOUT1 to 1.2 V", false});
    spec.example({"--write 0x40000030 0x0F", "Turn LED0..LED3 on through the housekeeping register", false});
    spec.addStandardOptions();
    return m;
}

}  // namespace monitor
