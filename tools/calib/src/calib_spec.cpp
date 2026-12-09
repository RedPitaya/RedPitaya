/**
 * @brief The option table of the new form of calib.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "calib_spec.h"

#include <cstdint>
#include <cstring>

namespace calibtool {

using rp::cli::Exit;
using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::ToolSpec;
using rp::cli::Type;

namespace board = rp::cli::board;

auto destructiveActions() -> const std::vector<std::string>& {
    static const std::vector<std::string> actions = {"write", "restore", "factory_reset", "defaults", "to_old"};
    return actions;
}

auto isNewForm(int argc, char** argv) -> bool {
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr && std::strncmp(argv[i], "--", 2) == 0 && std::strlen(argv[i]) > 2) {
            return true;
        }
    }
    return false;
}

auto reportActions() -> std::vector<std::string> {
    std::vector<std::string> a = {"read", "backup"};
    const auto& d = destructiveActions();
    a.insert(a.end(), d.begin(), d.end());
    return a;
}

namespace {

auto declareReport(ToolSpec& spec, ReportFields& f, const std::string& action) -> void {
    const auto field = [&](const char* path, FieldType type, const char* help) { return std::move(spec.field(path, type, help).action(action)); };
    f.model = field("model", FieldType::String, "Board model (hw-profiles)");
    f.zone = field("zone", FieldType::String, "The zone of the EEPROM the sets[] come from: user (what librp loads) or factory");
    f.source = field("source", FieldType::String,
                     "Where the values of the zone come from: factory (as in the factory zone), user (changed after the factory), default "
                     "(the defaults of the model: no calibration), mixed (some sets factory, some default)");
    f.inUse = field("in_use", FieldType::Bool,
                    "librp applies the values of this zone; false for the factory zone and for a user zone librp rejects (it then "
                    "applies the defaults)");
    f.sameAsFactory = field("same_as_factory", FieldType::Bool, "The user zone holds the same bytes as the factory zone; null when one can not be read")
                          .nullable();

    f.zoneName = field("zones[].name", FieldType::String, "user or factory");
    f.zoneReadable = field("zones[].readable", FieldType::Bool, "The zone could be read");
    f.zoneFormatId = field("zones[].format_id", FieldType::Int, "Layout of the data (dataStructureId): 1..4 old per-model layouts, 5 and 6 universal")
                         .nullable();
    f.zoneFormat = field("zones[].format", FieldType::String,
                         "Name of the layout: v1_125_14, v2_250_12, v3_125_14_4ch, v4_122_16, v5_universal, v6_universal_fpga; null: unknown")
                       .nullable();
    f.zoneWriteCount = field("zones[].write_count", FieldType::UInt, "The counter of writes (wpCheck), 0..255").nullable();
    f.zoneSizeBytes = field("zones[].size_bytes", FieldType::UInt, "Bytes of calibration data in the zone").unit("B").nullable();
    f.zoneTimestamp = field("zones[].timestamp", FieldType::String, "When it was written (universal layouts), UTC ISO 8601").nullable();
    f.zoneCommit = field("zones[].commit", FieldType::String, "Commit of the software that wrote it (universal layouts), hex").nullable();
    f.zoneBroken = field("zones[].broken", FieldType::Bool, "The data is not a valid calibration (unknown layout, missing parameters)");
    f.zoneSource = field("zones[].source", FieldType::String, "Source of the zone as \"source\" above; null when it can not be read").nullable();
    f.paramId = field("zones[].params[].id", FieldType::Int, "Id of a universal parameter; null in the old layouts").nullable();
    f.paramName = field("zones[].params[].name", FieldType::String, "Name of the stored parameter");
    f.paramValue = field("zones[].params[].value", FieldType::Int, "Stored value (raw, as calib -rv prints it)");

    f.setName = field("sets[].set", FieldType::String,
                      "adc_lv (1:1 input), adc_hv (1:20), adc_lv_ac, adc_hv_ac (AC coupling), dac_x1, dac_x5 (output gain)");
    f.setChannel = field("sets[].channel", FieldType::UInt, "Channel, from 1");
    f.setGain = field("sets[].gain", FieldType::Float, "Gain correction (1.0: none)");
    f.setOffset = field("sets[].offset", FieldType::Int, "Offset correction in ADC or DAC codes");
    f.setBaseScaleV = field("sets[].base_scale_v", FieldType::Float, "Base of the stored gain value").unit("V");
    f.setCalibValue = field("sets[].calib_value", FieldType::UInt, "Stored gain value (gain * base)");
    f.setFilterAa = field("sets[].filter_aa", FieldType::UInt, "Coefficient AA of the equalization filter in the FPGA; null: no filter").nullable();
    f.setFilterBb = field("sets[].filter_bb", FieldType::UInt, "Coefficient BB of the filter").nullable();
    f.setFilterPp = field("sets[].filter_pp", FieldType::UInt, "Coefficient PP of the filter").nullable();
    f.setFilterKk = field("sets[].filter_kk", FieldType::UInt, "Coefficient KK of the filter").nullable();
    f.setSource = field("sets[].source", FieldType::String, "factory, user or default (see \"source\")");
    f.setFactoryGain = field("sets[].factory_gain", FieldType::Float, "Gain in the factory zone; null when it has none").nullable();
    f.setFactoryOffset = field("sets[].factory_offset", FieldType::Int, "Offset in the factory zone").nullable();
    f.setDefaultGain = field("sets[].default_gain", FieldType::Float, "Default gain of the model");
    f.setDefaultOffset = field("sets[].default_offset", FieldType::Int, "Default offset of the model");
}

auto declareBackup(ToolSpec& spec, const std::string& action) -> BackupFields {
    const auto field = [&](const char* path, FieldType type, const char* help) { return std::move(spec.field(path, type, help).action(action)); };
    BackupFields b;
    b.md5 = field("backup.md5", FieldType::String, "MD5 of the header and the data, hex, as stored in the file");
    b.hashValid = field("backup.hash_valid", FieldType::Bool, "The stored MD5 matches the content");
    b.modelId = field("backup.model_id", FieldType::Int, "Model id of the board the backup was made on (rp_HPeModels_t)");
    b.modelName = field("backup.model", FieldType::String, "Model name of that board");
    b.mac = field("backup.mac", FieldType::String, "MAC address of that board, XX:XX:XX:XX:XX:XX");
    b.created = field("backup.created", FieldType::String, "When the backup was made, UTC ISO 8601");
    b.calibSizeBytes = field("backup.calib_size_bytes", FieldType::UInt, "Bytes of calibration data in the file").unit("B");
    b.formatId = field("backup.format_id", FieldType::Int, "Layout of the calibration data (see zones[].format_id); null: unknown").nullable();
    b.format = field("backup.format", FieldType::String, "Name of the layout; null: unknown").nullable();
    return b;
}

}  // namespace

auto makeCalib(const board::Context& ctx) -> Calib {
    Calib c{ToolSpec("calib", "Read the calibration of the fast ADC and DAC in the EEPROM: values, layout and where they come from."), {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = c.spec;
    board::applyModel(spec, ctx);
    spec.description(
        "The EEPROM holds two zones: the user zone, which librp loads, and the factory zone written at production. read compares "
        "them with each other and with the defaults of the model and tells per set and channel where the values come from. "
        "The old forms (-r, -rv, -rf, -u, -fu, -rb, -s FILE, -w, -wb, -d, -i, -o with their modifiers) run as before, without "
        "a confirmation: the factory scripts use them. The new form is used when an argument starts with \"--\"; its "
        "destructive actions need --yes and run the same old code. Needs root (the EEPROM).");

    spec.action("read").alias("--read").alias("-r").alias("-u").isDefault().option("factory").help(
        "Show the calibration of the user zone (--factory: of the factory zone), both zones and the source of every set");
    spec.action("backup")
        .alias("--backup")
        .option("factory")
        .option("out")
        .option("force")
        .option("sha256")
        .option("format")
        .help("Save the user zone (--factory: the factory zone) to the file --out, as the old -rb: MD5, model, MAC, time and the raw "
              "zone; restore writes it back");
    spec.action("backup_info")
        .alias("--backup-info")
        .arg("file", Type::Path, "A backup file made by --backup or the old -rb")
        .help("Show the header of a backup file and check its MD5, as the old -s FILE; does not read the EEPROM");
    spec.action("write")
        .alias("--write")
        .kind(Kind::Destructive)
        .option("factory")
        .option("new_format")
        .option("modify")
        .option("yes")
        .help("Write calibration values read from stdin, as the old -w: VALUE... in the old layout, ID VALUE... with --new_format");
    spec.action("restore")
        .alias("--restore")
        .kind(Kind::Destructive)
        .option("factory")
        .option("yes")
        .help("Write a backup made by --backup or the old -rb (stdin) after checking its model, MAC and MD5, as the old -wb");
    spec.action("factory_reset")
        .alias("--factory-reset")
        .kind(Kind::Destructive)
        .option("new_format")
        .option("yes")
        .help("Copy the factory zone into the user zone, as the old -d (--new_format: convert to the universal layout, -dn)");
    spec.action("defaults")
        .alias("--defaults")
        .kind(Kind::Destructive)
        .option("factory")
        .option("new_format")
        .option("filter_zero")
        .option("format_version")
        .option("yes")
        .help("Write the defaults of the model (no calibration), as the old -i");
    spec.action("to_old")
        .alias("--to-old")
        .kind(Kind::Destructive)
        .option("yes")
        .help("Convert the user zone to the old layout of the model (ecosystems 0.98..1.04), as the old -o");

    c.out = rp::cli::files::addOutputOptions(spec, {rp::cli::files::Format::Bin}, "backup");
    spec.option("factory").shortName('f').help("The factory zone instead of the user zone (old -f)");
    spec.option("new_format").alias("--new-format").help("The universal layout (old -n)");
    spec.option("modify").requiresOption("new_format").help("Change only the parameters given as ID VALUE and keep the others (old -m)");
    spec.option("filter_zero").alias("--filter-zero").help("Defaults with the ADC filter of the FPGA disabled (old -e)");
    spec.option("format_version")
        .alias("--format-version")
        .type(Type::UInt)
        .range(rp::cli::Range{5, 6})
        .def(uint64_t(6))
        .help("Universal layout of the defaults: 5 calibration in the API, 6 in the FPGA (old -5, -6)");
    spec.option("yes").kind(Kind::Destructive).help("Confirm a destructive action: without it write, restore, factory_reset, defaults and to_old end with E_PARAM");

    for (const auto& action : reportActions()) {
        declareReport(spec, c.report[action], action);
    }
    c.backup = declareBackup(spec, "backup");
    c.backupInfo = declareBackup(spec, "backup_info");
    const auto infoField = [&](const char* path, FieldType type, const char* help) { return std::move(spec.field(path, type, help).action("backup_info")); };
    c.info.file = infoField("backup.file", FieldType::String, "The backup file");
    c.info.sizeBytes = infoField("backup.size_bytes", FieldType::UInt, "Size of the file").unit("B");
    c.info.matchesModel = infoField("backup.matches_model", FieldType::Bool, "The backup is of the model of this board (restore checks it)").nullable();
    c.info.matchesMac = infoField("backup.matches_mac", FieldType::Bool, "The backup is of this board: its MAC address (restore checks it); null: unknown").nullable();
    for (const auto& action : destructiveActions()) {
        c.ran.emplace_back(action, spec.field("ran", FieldType::String, "The old form that was run, e.g. \"calib -wnm\"").action(action));
    }

    // E_HW: the EEPROM could not be read, or the old code of a destructive action failed;
    // E_IO: the backup file could not be written or read
    spec.exitCodes({Exit::Hw, Exit::Io});
    // runnableOnMock: reads only, the fake EEPROM of the unit tests answers them
    spec.example({"--json", "The calibration of the user zone, both zones and the source of every set", true});
    spec.example({"--factory --json", "The calibration of the factory zone", true});
    spec.example({"--backup --out /root/calib_backup.bin --json", "Save the user zone to a file (as calib -rb > FILE)", false});
    spec.example({"--backup-info /root/calib_backup.bin --json", "Check a backup file (as calib -s FILE)", false});
    spec.example({"-r", "The old form: the stored values in one line, as the factory scripts read them", false});
    spec.example({"--defaults --yes --new_format --json", "Reset the user zone to the defaults of the model (as calib -in)", false});
    spec.example({"--factory-reset --yes --json", "Copy the factory zone into the user zone (as calib -d)", false});
    spec.example({"--write --yes --new_format --modify --json", "Change some universal parameters, ID VALUE pairs from stdin (as calib -wnm)", false});
    spec.addStandardOptions();
    return c;
}

}  // namespace calibtool
