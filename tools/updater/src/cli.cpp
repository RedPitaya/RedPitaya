/**
 * @brief The rp-cli side of the updater.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "cli.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <regex>
#include <set>
#include <stdexcept>

#include "rp-cli/error.h"

namespace updater {

using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;

namespace {

auto trimmed(const std::string& s) -> std::string {
    const auto begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) {
        return {};
    }
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

auto toUInt(const std::string& s) -> std::optional<uint64_t> {
    if (s.empty() || s.size() > 18 || s.find_first_not_of("0123456789") != std::string::npos) {
        return std::nullopt;
    }
    return std::stoull(s);
}

auto orNull(const std::optional<std::string>& v) -> Json {
    return v ? Json(*v) : Json();
}

auto orNull(const std::optional<uint64_t>& v) -> Json {
    return v ? Json(*v) : Json();
}

auto splitUser(const std::string& auth, std::string& user, std::string& password) -> bool {
    const auto colon = auth.find(':');
    if (colon == std::string::npos || auth.find(':', colon + 1) != std::string::npos) {
        return false;  // the old parser takes exactly two parts
    }
    user = auth.substr(0, colon);
    password = auth.substr(colon + 1);
    return true;
}

auto listLocal(const UpdaterFields::Local& f, Backend& backend, rp::cli::Output& out) -> int {
    out.set(f.directory, kDownloadDir);
    out.result()["ecosystems"] = Json::array();
    const auto files = backend.localFiles();
    for (size_t i = 0; i < files.size(); ++i) {
        const auto& file = files[i];
        const auto parts = parseEcosystemName(file.name);
        out.set(f.name, {i}, file.name);
        out.set(f.version, {i}, orNull(parts.version));
        out.set(f.build, {i}, orNull(parts.build));
        out.set(f.commit, {i}, orNull(parts.commit));
        out.set(f.sizeBytes, {i}, orNull(file.sizeBytes));
        out.set(f.valid, {i}, file.valid);
    }
    return 0;
}

auto writeRemote(const UpdaterFields::Remote& f, const std::string& server, const std::vector<std::string>& files, rp::cli::Output& out) -> void {
    out.set(f.server, server);
    out.result()["builds"] = Json::array();
    for (size_t i = 0; i < files.size(); ++i) {
        const auto parts = parseEcosystemName(files[i]);
        out.set(f.name, {i}, files[i]);
        out.set(f.version, {i}, orNull(parts.version));
        out.set(f.build, {i}, orNull(parts.build));
        out.set(f.commit, {i}, orNull(parts.commit));
        out.set(f.url, {i}, server + files[i]);
    }
    out.set(f.latest, files.empty() ? Json() : Json(files.back()));
}

[[noreturn]] auto serverFailed(const std::string& server, const std::string& remedy) -> void {
    Json details = Json::object();
    details["server"] = server;
    fail(Exit::Io, "Cannot get the list of ecosystems from the server", details, remedy);
}

auto listNightly(const UpdaterFields::Remote& f, Backend& backend, rp::cli::Output& out) -> int {
    std::vector<std::string> files;
    if (!backend.nightlyBuilds(files)) {
        serverFailed(kNightlyServer, "Check the network of the board: DNS and the route to downloads.redpitaya.com.");
    }
    writeRemote(f, kNightlyServer, files, out);
    return 0;
}

auto login(const rp::cli::Values& values, Backend& backend, std::string& user, std::string& password) -> void {
    if (values.isExplicit("auth")) {
        const auto auth = values.get<std::string>("auth");
        if (!splitUser(auth, user, password)) {
            Json details = Json::object();
            details["option"] = "auth";
            fail(Exit::Param, "--auth takes USER:PASSWORD", details, "Give the login as -a USER:PASSWORD (one colon).");
        }
    }
    // as the old code: the file only when neither is given
    if (user.empty() && password.empty()) {
        const auto cred = backend.credentials();
        if (cred.size() == 2) {
            user = cred[0];
            password = cred[1];
        }
    }
}

auto listProduction(const UpdaterFields::Remote& f, const rp::cli::Values& values, Backend& backend, rp::cli::Output& out) -> int {
    std::string user;
    std::string password;
    login(values, backend, user, password);
    std::vector<std::string> files;
    if (!backend.productionBuilds(user, password, files)) {
        serverFailed(kProductionServer,
                     "Check the network of the board and the login of the production server: -a USER:PASSWORD or /opt/redpitaya/prod_cred.txt "
                     "(user and password on two lines).");
    }
    writeRemote(f, kProductionServer, files, out);
    return 0;
}


const char* const kNetworkRemedy = "Check the network of the board: DNS and the route to downloads.redpitaya.com.";

[[noreturn]] auto paramError(const std::string& message, const std::string& option, const std::string& value, const std::string& remedy) -> void {
    Json details = Json::object();
    details["argument"] = option;
    details["value"] = value;
    fail(Exit::Param, message, details, remedy);
}

auto md5Files(const UpdaterFields& f, const rp::cli::Values& values, Backend& backend, rp::cli::Output& out) -> int {
    out.result()["files"] = Json::array();
    size_t i = 0;
    // as the old -m: split at ',', an empty part is a file name too
    std::string list = values.get<std::string>("files");
    size_t start = 0;
    while (true) {
        const auto comma = list.find(',', start);
        const std::string path = list.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        std::string hash;
        out.set(f.md5Path, {i}, path);
        out.set(f.md5Hash, {i}, backend.md5(path, hash) ? Json(hash) : Json());
        ++i;
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
    }
    return 0;
}

auto isFileName(const std::string& s) -> bool {
    return parseEcosystemName(s).build.has_value();
}

auto buildNumber(const std::string& s) -> std::optional<uint64_t> {
    const auto n = toUInt(s);
    return n && *n != 0 ? n : std::nullopt;
}

// The file of a build on a server: a file name as given, a number looked up in the list.
auto remoteFile(const std::string& build, const std::vector<std::string>& files) -> std::optional<std::string> {
    const auto n = buildNumber(build);
    for (const auto& file : files) {
        if (parseEcosystemName(file).build == n) {
            return file;
        }
    }
    return std::nullopt;
}

auto writeDownload(const UpdaterFields::Download& d, Backend& backend, const std::string& file, bool downloaded, rp::cli::Output& out) -> void {
    out.set(d.file, file);
    out.set(d.path, std::string(kDownloadDir) + "/" + file);
    out.set(d.sizeBytes, orNull(backend.sizeOf(file)));
    out.set(d.valid, backend.isValid(file));
    out.set(d.downloaded, downloaded);
}

auto fetch(Backend& backend, const std::string& url, const std::string& user, const std::string& password) -> void {
    if (!backend.download(url, user, password)) {
        Json details = Json::object();
        details["url"] = url;
        fail(Exit::Io, "The download failed", details, kNetworkRemedy);
    }
}

auto downloadAction(const UpdaterFields& f, const rp::cli::Values& values, Backend& backend, rp::cli::Output& out) -> int {
    const std::string& action = values.action();
    const auto& d = f.download(action);
    if (action == "download") {
        const std::string url = values.get<std::string>("url");
        static const std::regex pattern(R"(^(https?):\/\/([^\s\/$.?#].[^\s]*\.zip)$)", std::regex_constants::icase);  // options.cpp isValidURL
        if (!std::regex_match(url, pattern)) {
            paramError("Not an http(s) URL of a .zip file: " + url, "url", url, "Give the URL of an ecosystem .zip.");
        }
        fetch(backend, url, "", "");
        writeDownload(d, backend, url.substr(url.rfind('/') + 1), true, out);
        return 0;
    }
    const bool production = action == "download_prod";
    const std::string build = values.get<std::string>("build");
    std::string user;
    std::string password;
    if (production) {
        login(values, backend, user, password);
    }
    const std::string server = production ? kProductionServer : kNightlyServer;
    std::string file = build;
    if (!isFileName(build)) {
        if (!buildNumber(build)) {
            paramError("Not a build number or an ecosystem file name: " + build, "build", build, "Give a build number (902) or a file name from -r/-p.");
        }
        std::vector<std::string> files;
        const bool ok = production ? backend.productionBuilds(user, password, files) : backend.nightlyBuilds(files);
        if (!ok) {
            serverFailed(server, kNetworkRemedy);
        }
        const auto found = remoteFile(build, files);
        if (!found) {
            paramError("No build " + build + " on the server", "build", build, std::string("List the builds with ") + (production ? "-p" : "-r") + " --json.");
        }
        file = *found;
    }
    fetch(backend, server + file, user, password);
    writeDownload(d, backend, file, true, out);
    return 0;
}

auto installFile(const UpdaterFields::Install& i, Backend& backend, const std::string& file, rp::cli::Output& out, const std::string& root) -> void {
    std::optional<bool> osMatches;
    if (const auto os = readCurrentVersion(root).os) {
        osMatches = file.find(*os) != std::string::npos;
        if (!*osMatches) {
            out.warn("The current OS version does not match the one being installed", Json::object());
        }
    }
    const int code = backend.install(file);
    if (code != 0) {
        Json details = Json::object();
        details["file"] = file;
        details["code"] = code;
        fail(Exit::Generic, "Fatal error while updating the ecosystem", details, "Check the free space of the SD card and the archive (-l --json); the board may need the old ecosystem written again.");
    }
    out.set(i.file, file);
    out.set(i.reboot, true);
    out.set(i.osMatches, osMatches ? Json(*osMatches) : Json());
}

auto installAction(const UpdaterFields& f, const rp::cli::Values& values, Backend& backend, rp::cli::Output& out, const std::string& root) -> int {
    const std::string build = values.get<std::string>("build");
    std::optional<std::string> file;
    if (isFileName(build)) {
        file = build;
    } else if (buildNumber(build)) {
        for (const auto& local : backend.localFiles()) {
            if (parseEcosystemName(local.name).build == buildNumber(build)) {
                file = local.name;
                break;
            }
        }
    }
    if (!file) {
        paramError("No ecosystem found to install: " + build, "build", build, "Download it first (-n BUILD); -l --json lists the downloaded ones.");
    }
    installFile(f.install("install"), backend, *file, out, root);
    return 0;
}

auto lastAction(const UpdaterFields& f, Backend& backend, rp::cli::Output& out, const std::string& root) -> int {
    std::vector<std::string> files;
    if (!backend.nightlyBuilds(files)) {
        serverFailed(kNightlyServer, kNetworkRemedy);
    }
    if (files.empty()) {
        fail(Exit::Io, "The server lists no nightly build", Json::object(), kNetworkRemedy);
    }
    const std::string file = files.back();
    bool downloaded = false;
    if (!backend.isValid(file)) {
        fetch(backend, kNightlyServer + file, "", "");
        downloaded = true;
    }
    if (!backend.isValid(file)) {
        Json details = Json::object();
        details["file"] = file;
        fail(Exit::Io, "The downloaded archive is broken: " + file, details, "Run it again; on repeated failures check the network of the board.");
    }
    writeDownload(f.download("last"), backend, file, downloaded, out);
    installFile(f.install("last"), backend, file, out, root);
    return 0;
}

auto showCurrent(const UpdaterFields::Current& f, rp::cli::Output& out, const std::string& root) -> int {
    const auto v = readCurrentVersion(root);
    if (out.isJson()) {
        out.set(f.version, orNull(v.version));
        out.set(f.build, orNull(v.build));
        out.set(f.commit, orNull(v.commit));
        out.set(f.os, orNull(v.os));
        return 0;
    }
    const auto text = [](const std::optional<std::string>& s) { return s ? *s : std::string("unknown"); };
    std::fprintf(out.text(), "Version: %s\n", text(v.version).c_str());
    std::fprintf(out.text(), "Build: %s\n", v.build ? std::to_string(*v.build).c_str() : "unknown");
    std::fprintf(out.text(), "Commit: %s\n", text(v.commit).c_str());
    std::fprintf(out.text(), "OS: %s\n", text(v.os).c_str());
    return 0;
}

}  // namespace

auto parseEcosystemName(const std::string& fileName) -> EcosystemName {
    // the names of the old checks (options.cpp isValidFileName), the commit of a production build has two parts
    static const std::regex pattern(R"(^ecosystem-(\d+\.\d+)-(\d+)-([0-9a-f]+(?:_[0-9a-f]+)?)\.zip$)", std::regex_constants::icase);
    EcosystemName parts;
    std::smatch m;
    if (std::regex_match(fileName, m, pattern)) {
        parts.version = m[1].str();
        parts.build = toUInt(m[2].str());
        parts.commit = m[3].str();
    }
    return parts;
}

auto readCurrentVersion(const std::string& root) -> CurrentVersion {
    CurrentVersion v;
    const std::string base = root.empty() || root.back() == '/' ? root : root + "/";
    // "# Version: 2.07-902", "# Build: 902", "# Commit: ..." of the ecosystem zip (Makefile.x86, GREET_MSG)
    if (std::ifstream in(base + "opt/redpitaya/version.txt"); in) {
        std::optional<std::string> build;
        std::string line;
        while (std::getline(in, line)) {
            const auto take = [&](const char* key, std::optional<std::string>& to) {
                const auto at = line.find(key);
                if (at != std::string::npos && !to) {
                    const std::string value = trimmed(line.substr(at + std::strlen(key)));
                    if (!value.empty()) {
                        to = value;
                    }
                }
            };
            take("Version:", v.version);
            take("Build:", build);
            take("Commit:", v.commit);
        }
        if (build) {
            v.build = toUInt(*build);
        }
    }
    // the ubuntu image writes its version to /root/.version (also read by the old install)
    if (std::ifstream in(base + "root/.version"); in) {
        std::string line;
        std::getline(in, line);
        if (line = trimmed(line); !line.empty()) {
            v.os = line;
        }
    }
    return v;
}

auto legacyArgs(const rp::cli::Values& values) -> std::vector<std::string> {
    struct Form {
        const char* action;
        const char* form;
        const char* arg;  // nullptr: no argument
    };
    static const Form forms[] = {
        {"list", "-l", nullptr},         {"list_nb", "-r", nullptr},       {"list_prod", "-p", nullptr},     {"md5", "-m", "files"},
        {"download", "-d", "url"},       {"download_nb", "-n", "build"},   {"download_prod", "-t", "build"}, {"install", "-i", "build"},
        {"last", "-e", nullptr},         {"webcontrol", "-w", nullptr},
    };
    std::vector<std::string> args;
    if (values.actionForm().empty()) {
        return args;  // no action: the old usage
    }
    // the options first: the old parser stops at -m
    if (values.isExplicit("progress") && values.get<bool>("progress")) {
        args.emplace_back("-v");
    }
    if (values.isExplicit("short_progress") && values.get<bool>("short_progress")) {
        args.emplace_back("-s");
    }
    if (values.isExplicit("auth")) {
        args.emplace_back("-a");
        args.push_back(values.get<std::string>("auth"));
    }
    for (const auto& f : forms) {
        if (values.action() == f.action) {
            args.emplace_back(f.form);
            if (f.arg != nullptr) {
                args.push_back(values.get<std::string>(f.arg));
            }
            return args;
        }
    }
    fail(Exit::Internal, "No old form for the action '" + values.action() + "'");  // the table and this list disagree
}

auto dispatch(const Updater& updater, const rp::cli::Values& values, rp::cli::Output& out, Backend& backend, const LegacyRunner& legacy, const std::string& root)
    -> int {
    const std::string& action = values.action();
    const UpdaterFields& f = updater.fields;
    if (action == "current" && (out.isJson() || !values.actionForm().empty())) {
        return showCurrent(f.current, out, root);
    }
    if (!out.isJson()) {
        // the text of every old action comes from the old code, byte for byte
        return legacy(legacyArgs(values));
    }
    if (action == "list") {
        return listLocal(f.local, backend, out);
    }
    if (action == "list_nb") {
        return listNightly(f.nightly, backend, out);
    }
    if (action == "list_prod") {
        return listProduction(f.production, values, backend, out);
    }
    if (action == "md5") {
        return md5Files(f, values, backend, out);
    }
    if (action == "download" || action == "download_nb" || action == "download_prod") {
        return downloadAction(f, values, backend, out);
    }
    if (action == "install") {
        return installAction(f, values, backend, out, root);
    }
    if (action == "last") {
        return lastAction(f, backend, out, root);
    }
    // the websocket mode is a service: checked before anything is done
    Json details = Json::object();
    details["action"] = values.actionForm();
    fail(Exit::Param, "'" + values.actionForm() + "' has no JSON form", details, "Run it without --json: it is the service of the updater web application.");
}

}  // namespace updater
