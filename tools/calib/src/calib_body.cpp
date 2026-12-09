/**
 * @brief The body of the new form of calib.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "calib_body.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>

#include "calib_backup.h"
#include "rp-cli/error.h"
#include "rp-cli/files.h"
#include "rp-cli/json.h"
#include "rp_hw-profiles.h"

namespace calibtool {

using rp::cli::Exit;
using rp::cli::Json;

auto legacyArgs(const std::string& action, const rp::cli::Values& values) -> std::string {
    const auto flag = [&](const char* name) { return values.has(name) && values.get<bool>(name); };
    std::string a = "-";
    if (action == "write") {
        a += "w";
    } else if (action == "restore") {
        a += "wb";
    } else if (action == "factory_reset") {
        a += "d";
    } else if (action == "defaults") {
        a += "i";
    } else if (action == "to_old") {
        a += "o";
    } else {
        rp::cli::fail(Exit::Internal, "No old form for the action '" + action + "'");
    }
    if (flag("factory")) {
        a += "f";
    }
    if (flag("new_format")) {
        a += "n";
    }
    if (flag("modify")) {
        a += "m";
    }
    if (flag("filter_zero")) {
        a += "e";
    }
    if (action == "defaults" && values.has("format_version") && values.get<uint64_t>("format_version") == 5) {
        a += "5";
    }
    return a;
}

namespace {

auto isDestructive(const std::string& action) -> bool {
    const auto& d = destructiveActions();
    return std::find(d.begin(), d.end(), action) != d.end();
}

// The MAC address of this board (hw-profiles), as the old -rb and -wb take it.
auto boardMac(uint8_t mac[6]) -> bool {
    char* text = nullptr;
    return rp_HPGetModelETH_MAC_Address(&text) == RP_HP_OK && text != nullptr && parseMac(text, mac);
}

auto setBackupFields(const BackupFields& f, const BackupInfo& b, rp::cli::Output& out) -> void {
    out.set(f.md5, b.md5);
    out.set(f.hashValid, b.hashValid);
    out.set(f.modelId, static_cast<int>(b.header.model_id));
    out.set(f.modelName, std::string(b.header.model_name));
    out.set(f.mac, formatMac(b.header.mac));
    out.set(f.created, unixToIso(b.header.timestamp));
    out.set(f.calibSizeBytes, static_cast<uint64_t>(b.zone.size()));
    const int id = b.zone.empty() ? 0 : b.zone[0];
    const auto name = formatName(id);
    out.set(f.formatId, name ? Json(id) : Json());
    out.set(f.format, name ? Json(*name) : Json());
}

auto printBackupText(const BackupInfo& b, FILE* f) -> void {
    const auto name = formatName(b.zone.empty() ? 0 : b.zone[0]);
    std::fprintf(f, "MD5 hash:      %s (%s)\n", b.md5.c_str(), b.hashValid ? "valid" : "NOT VALID");
    std::fprintf(f, "Board model:   %s (%d)\n", b.header.model_name, static_cast<int>(b.header.model_id));
    std::fprintf(f, "MAC address:   %s\n", formatMac(b.header.mac).c_str());
    std::fprintf(f, "Created:       %s\n", unixToIso(b.header.timestamp).c_str());
    std::fprintf(f, "Calib. size:   %zu bytes, layout %s\n", b.zone.size(), name ? name->c_str() : "unknown");
}

auto runBackup(const Calib& c, const rp::cli::board::BoardFacts& facts, const Env& env, const rp::cli::Values& values, rp::cli::Output& out)
    -> int {
    namespace files = rp::cli::files;
    const bool factory = values.has("factory") && values.get<bool>("factory");
    files::FileList list(out, c.out);
    const auto target = files::outputTarget(values, c.out);
    if (!target) {
        rp::cli::fail(Exit::Param, "--backup needs --out FILE", Json::object(), "Add --out /root/calib_backup.bin (the old form: calib -rb > FILE)");
    }
    const ZoneBytes zb = env.reader(factory);
    if (zb.code != 0 || zb.bytes.empty()) {
        Json d = Json::object();
        d["zone"] = factory ? "factory" : "user";
        d["code"] = zb.code;
        rp::cli::fail(Exit::Hw, std::string("Can not read the ") + (factory ? "factory" : "user") + " zone of the EEPROM", d, "Run as root");
    }
    uint8_t mac[6];
    if (!boardMac(mac)) {
        rp::cli::fail(Exit::Hw, "Can not read the MAC address of the board (hw-profiles)", Json::object(), "");
    }
    const uint64_t now = env.now ? env.now() : static_cast<uint64_t>(std::time(nullptr));
    const std::vector<uint8_t> bytes = makeBackup(facts.modelId, facts.modelName, mac, now, zb.bytes);
    auto sink = files::Sink::open(*target, bytes.size());
    sink->write(bytes.data(), bytes.size());
    const files::FileInfo info = sink->commit();
    list.add(info);

    const auto parsed = parseBackup(bytes);
    setBackupFields(c.backup, *parsed, out);
    if (!out.isJson()) {
        std::fprintf(stdout, "Backup of the %s zone: %s (%llu bytes)\n", factory ? "factory" : "user", info.path.c_str(),
                     static_cast<unsigned long long>(info.sizeBytes));
        printBackupText(*parsed, stdout);
        std::fprintf(stdout, "\n");
    }
    const Report report = makeReport(env.reader, facts.modelId, facts.modelName, factory);
    writeReport(report, c.report.at("backup"), out);
    return 0;
}

auto runBackupInfo(const Calib& c, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out) -> int {
    const std::string path = values.get<std::string>("file");
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        Json d = Json::object();
        d["file"] = path;
        rp::cli::fail(Exit::Io, "Can not open the backup file " + path, d, "Check the path");
    }
    const std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto b = parseBackup(file);
    if (!b) {
        Json d = Json::object();
        d["file"] = path;
        d["size_bytes"] = static_cast<uint64_t>(file.size());
        rp::cli::fail(Exit::Param, "Not a calib backup file (too short): " + path, d, "Make one with calib --backup --out FILE");
    }
    // how it fits this board: null when the board can not tell
    Json matchesModel;
    try {
        matchesModel = ctx.facts().modelId == static_cast<int>(b->header.model_id);
    } catch (const rp::cli::CliError&) {
    }
    uint8_t mac[6];
    const Json matchesMac = boardMac(mac) ? Json(std::equal(mac, mac + 6, b->header.mac)) : Json();

    out.set(c.info.file, path);
    out.set(c.info.sizeBytes, static_cast<uint64_t>(file.size()));
    out.set(c.info.matchesModel, matchesModel);
    out.set(c.info.matchesMac, matchesMac);
    setBackupFields(c.backupInfo, *b, out);
    if (!out.isJson()) {
        std::fprintf(stdout, "File:          %s (%zu bytes)\n", path.c_str(), file.size());
        printBackupText(*b, stdout);
        const auto yn = [](const Json& j) { return j.isNull() ? "unknown" : (j.asBool() ? "yes" : "NO"); };
        std::fprintf(stdout, "This board:    model %s, MAC %s\n", yn(matchesModel), yn(matchesMac));
    }
    if (!b->hashValid) {
        out.warn("The MD5 of " + path + " does not match its content: the file is damaged, restore refuses it");
    }
    return 0;
}

}  // namespace

auto run(const Calib& c, const rp::cli::board::Context& ctx, const Env& env, const rp::cli::Values& values, rp::cli::Output& out) -> int {
    const std::string action = values.action().empty() ? "read" : values.action();
    if (action == "backup_info") {
        return runBackupInfo(c, ctx, values, out);  // the file only, no EEPROM
    }
    const auto& facts = ctx.facts();  // E_HW when the model can not be read (the old code fails too)
    if (action == "backup") {
        return runBackup(c, facts, env, values, out);
    }
    bool factoryZone = values.has("factory") && values.get<bool>("factory");

    if (isDestructive(action)) {
        const std::string args = legacyArgs(action, values);
        if (!(values.has("yes") && values.get<bool>("yes"))) {
            Json d = Json::object();
            d["action"] = action;
            d["old_form"] = "calib " + args;
            rp::cli::fail(Exit::Param, "The action '" + action + "' changes the calibration in the EEPROM and needs --yes", d,
                          "Check the command, then add --yes; a backup first: calib --backup --out FILE");
        }
        const int code = env.legacy({args}, out.isJson());
        if (code != 0) {
            Json d = Json::object();
            d["action"] = action;
            d["old_form"] = "calib " + args;
            d["old_exit_code"] = code;
            rp::cli::fail(Exit::Hw, "calib " + args + " failed with exit code " + std::to_string(code), d,
                          "See its messages above on stderr");
        }
        for (const auto& [name, field] : c.ran) {
            if (name == action) {
                out.set(field, "calib " + args);
            }
        }
        // the zone that was written: the factory zone only with --factory (write, restore, defaults)
        factoryZone = factoryZone && action != "factory_reset" && action != "to_old";
    }

    const Report report = makeReport(env.reader, facts.modelId, facts.modelName, factoryZone);
    writeReport(report, c.report.at(action), out);
    return 0;
}

}  // namespace calibtool
