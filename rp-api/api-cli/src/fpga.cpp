/**
 * @brief Who holds the FPGA: the state from files, the holders, E_BUSY.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/fpga.h"

#include <cerrno>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <vector>
#include <sstream>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rp-cli/error.h"
#include "rp-cli/lease.h"
#include "rp-cli/locks.h"

namespace fs = std::filesystem;

namespace rp::cli::board {

namespace {

constexpr uint16_t kWebAppPort = 9002;  // the websocket of a running bazaar application (ws_server)
constexpr uint16_t kStreamingPorts[] = {18900, 18901, 18902, 18903};  // the streaming server
constexpr uint16_t kScpiPort = 5000;                                   // scpi-server (LISTEN_PORT)

auto path(const std::string& root, const std::string& rel) -> fs::path {
    return fs::path(root) / rel;
}

auto readText(const fs::path& p) -> std::optional<std::string> {
    std::ifstream in(p, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

auto trimmed(std::string s) -> std::string {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

// Is <name> an image of some model: opt/redpitaya/fpga/<model>/<name>/fpga.bin (a few stats, not a
// walk over every image of every model).
auto isImage(const std::string& name, const std::vector<fs::path>& models) -> bool {
    std::error_code ec;
    for (const auto& m : models) {
        if (fs::exists(m / name / "fpga.bin", ec)) {
            return true;
        }
    }
    return false;
}

// overlay.sh writes "<name>" or, for a file of the user, "<name>_<file>[_<devicetree>]";
// a name may have '_' itself ("stream_app"): the longest prefix before a '_' that is an image.
auto splitImage(const std::string& root, const std::string& image, FpgaState& st) -> void {
    std::vector<fs::path> models;
    std::error_code ec;
    for (const auto& m : fs::directory_iterator(path(root, "opt/redpitaya/fpga"), ec)) {
        if (m.is_directory(ec)) {
            models.push_back(m.path());
        }
    }
    if (isImage(image, models)) {
        st.base = image;
        return;
    }
    for (auto cut = image.rfind('_'); cut != std::string::npos && cut > 0; cut = image.rfind('_', cut - 1)) {
        if (isImage(image.substr(0, cut), models)) {
            st.base = image.substr(0, cut);
            st.custom = true;
            return;
        }
    }
}

// "FPGA md5sum: <md5>  <file>" and the output of date as the last line (overlay.sh).
auto readUpdateFile(const std::string& root, FpgaState& st) -> void {
    const auto text = readText(path(root, "tmp/update_fpga.txt"));
    if (!text) {
        return;
    }
    std::istringstream in(*text);
    std::string line;
    std::string last;
    while (std::getline(in, line)) {
        const std::string key = "FPGA md5sum:";
        if (const auto at = line.find(key); at != std::string::npos) {
            std::istringstream words(line.substr(at + key.size()));
            std::string md5;
            if (words >> md5) {
                st.md5 = md5;
            }
        } else if (!trimmed(line).empty()) {
            last = trimmed(line);
        }
    }
    if (st.md5 && !last.empty()) {
        st.loadedAt = last;
    }
}

auto readWebApp(const std::string& root) -> WebApp {
    WebApp app;
    if (const auto text = readText(path(root, "run/redpitaya/web_app"))) {
        std::istringstream in(*text);
        std::string line;
        while (std::getline(in, line)) {
            line = trimmed(line);
            if (line.rfind("app=", 0) == 0 && line.size() > 4) {
                app.id = line.substr(4);
            } else if (line.rfind("since=", 0) == 0) {
                try {
                    app.since = std::stoll(line.substr(6));
                } catch (const std::exception&) {
                }
            }
        }
    }
    if (app.id) {
        // "name" of info.json; a plain scan: the file is a flat object written by the build
        if (const auto info = readText(path(root, "opt/redpitaya/www/apps/" + *app.id + "/info/info.json"))) {
            const auto key = info->find("\"name\"");
            const auto colon = key == std::string::npos ? std::string::npos : info->find(':', key);
            const auto open = colon == std::string::npos ? std::string::npos : info->find('"', colon);
            const auto close = open == std::string::npos ? std::string::npos : info->find('"', open + 1);
            if (close != std::string::npos && close > open + 1) {
                app.title = info->substr(open + 1, close - open - 1);
            }
        }
        if (!app.title && *app.id == "main_menu") {
            app.title = "Main page and settings";  // main_menu has no info.json
        }
    }
    return app;
}

auto webAppName(const WebApp& app) -> std::string {
    if (app.title && app.id) {
        return "the web application '" + *app.title + "' (" + *app.id + ")";
    }
    if (app.id) {
        return "the web application " + *app.id;
    }
    return "a web application (its name is not known on this build)";
}

auto orNull(const std::optional<std::string>& v) -> Json {
    return v ? Json(*v) : Json();
}

}  // namespace

namespace detail {

auto listeningPorts(const std::string& procNetTcp) -> std::vector<uint16_t> {
    std::vector<uint16_t> ports;
    std::istringstream in(procNetTcp);
    std::string line;
    std::getline(in, line);  // the header
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::string slot;
        std::string local;
        std::string remote;
        std::string state;
        if (!(words >> slot >> local >> remote >> state) || state != "0A") {  // 0A: TCP_LISTEN
            continue;
        }
        const auto colon = local.rfind(':');
        if (colon == std::string::npos) {
            continue;
        }
        try {
            const unsigned long port = std::stoul(local.substr(colon + 1), nullptr, 16);
            if (port <= 0xFFFF) {
                ports.push_back(static_cast<uint16_t>(port));
            }
        } catch (const std::exception&) {
        }
    }
    return ports;
}

}  // namespace detail

auto readFpgaState(const std::string& root) -> FpgaState {
    FpgaState st;
    if (const auto inf = readText(path(root, "tmp/loaded_fpga.inf"))) {
        if (const std::string image = trimmed(*inf); !image.empty()) {
            st.image = image;
            splitImage(root, image, st);
        }
    }
    if (const auto status = readText(path(root, "configfs/device-tree/overlays/Full/status"))) {
        st.applied = trimmed(*status) == "applied";
    }
    readUpdateFile(root, st);

    std::set<uint16_t> ports;
    for (const char* file : {"proc/net/tcp", "proc/net/tcp6"}) {
        if (const auto text = readText(path(root, file))) {
            for (const uint16_t p : detail::listeningPorts(*text)) {
                ports.insert(p);
            }
        }
    }
    if (ports.count(kWebAppPort) != 0) {
        st.webApp = readWebApp(root);
    }
    // the servers by their ports: reading /proc/<pid>/comm of every process took ~10 ms on a board
    st.scpi = ports.count(kScpiPort) != 0;
    for (const uint16_t p : kStreamingPorts) {
        st.streaming = st.streaming || ports.count(p) != 0;
    }
    st.now = static_cast<int64_t>(std::time(nullptr));
    st.lease = readLease(root);
    st.leaseIsCallers = st.lease && isLeaseToken(callerLeaseToken(), root);
    for (auto& h : lockHolders(root)) {
        if (h.details.at("pid").isNull() || h.details.at("pid").asInt() != ::getpid()) {
            st.locks.push_back(std::move(h));
        }
    }
    return st;
}

auto fpgaHolders(const FpgaState& st, std::string_view needed, std::string_view tool) -> std::vector<Holder> {
    std::vector<Holder> holders;
    const std::string toolName(tool);
    const std::string neededName(needed);
    if (st.lease && st.lease->until > st.now && !st.leaseIsCallers) {
        holders.push_back(leaseAsHolder(*st.lease, st.now));
    }
    if (st.webApp) {
        // the id names the application to stop; a bazaar that does not say it: the id of its folder
        const std::string stop = "curl http://localhost/bazaar?stop=" + st.webApp->id.value_or("<id of the application>");
        Holder h{"web_app", "The FPGA is used by " + webAppName(*st.webApp), "Close the application in the web interface, or stop it: " + stop, Json::object()};
        h.details["holder"] = h.kind;
        h.details["app"] = orNull(st.webApp->id);
        h.details["title"] = orNull(st.webApp->title);
        h.details["since"] = st.webApp->since ? Json(*st.webApp->since) : Json();
        holders.push_back(std::move(h));
    }
    if (st.scpi) {
        Holder h{"service", "The SCPI server (redpitaya_scpi.service) is running", "Stop it on the SCPI page or: systemctl stop redpitaya_scpi", Json::object()};
        h.details["holder"] = h.kind;
        h.details["unit"] = "redpitaya_scpi.service";
        holders.push_back(std::move(h));
    }
    if (st.streaming) {
        Holder h{"service", "The streaming server (redpitaya_streaming.service) is running", "Stop it on the streaming page or: systemctl stop redpitaya_streaming", Json::object()};
        h.details["holder"] = h.kind;
        h.details["unit"] = "redpitaya_streaming.service";
        holders.push_back(std::move(h));
    }
    for (const auto& h : st.locks) {
        if (h.details.at("subsystem").asString() == "board") {
            holders.push_back(h);  // a reset or an FPGA load in progress
        }
    }
    const std::string load = "Load it: /opt/redpitaya/sbin/overlay.sh " + neededName + " (or run " + toolName + " with --load-fpga)";
    if (!st.image || !st.applied) {
        Holder h{"fpga_image", "No FPGA image is loaded, " + toolName + " needs '" + neededName + "'", load, Json::object()};
        h.details["holder"] = h.kind;
        h.details["loaded"] = orNull(st.image);
        h.details["applied"] = st.applied;
        holders.push_back(std::move(h));
    } else if (st.base.value_or(*st.image) != neededName) {
        Holder h{"fpga_image", "The loaded FPGA image is '" + *st.image + "', " + toolName + " needs '" + neededName + "'", load, Json::object()};
        h.details["holder"] = h.kind;
        h.details["loaded"] = *st.image;
        holders.push_back(std::move(h));
    }
    return holders;
}

namespace {

// E_BUSY with the first holder; details: its own, "holders": all, "image", "needed".
[[noreturn]] auto throwBusy(const std::vector<Holder>& holders, const FpgaState& st, std::string_view needed) -> void {
    Error e{Exit::Busy, holders.front().message, holders.front().remedy, holders.front().details};
    Json list = Json::array();
    for (const auto& h : holders) {
        Json x = h.details;
        x["message"] = h.message;
        x["remedy"] = h.remedy;
        list.pushBack(std::move(x));
    }
    e.details["holders"] = std::move(list);
    e.details["image"] = orNull(st.image);
    e.details["needed"] = std::string(needed);
    throw CliError(std::move(e));
}

auto lastLines(const std::string& text, size_t count) -> std::string {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!trimmed(line).empty()) {
            lines.push_back(trimmed(line));
        }
    }
    std::string s;
    for (size_t i = lines.size() > count ? lines.size() - count : 0; i < lines.size(); ++i) {
        s += (s.empty() ? "" : " | ") + lines[i];
    }
    return s;
}

}  // namespace

auto requireFpga(std::string_view needed, std::string_view tool, Output* out, const std::string& root) -> FpgaState {
    FpgaState st = readFpgaState(root);
    const auto holders = fpgaHolders(st, needed, tool);
    if (!holders.empty()) {
        throwBusy(holders, st, needed);
    }
    if (st.custom && out != nullptr) {
        Json d = Json::object();
        d["image"] = *st.image;
        d["base"] = orNull(st.base);
        d["md5"] = orNull(st.md5);
        out->warn("A custom FPGA image is loaded ('" + *st.image + "'" + (st.md5 ? ", md5 " + *st.md5 : std::string()) + "): taken as '" + std::string(needed) + "'", d);
    }
    return st;
}

auto runCommand(const std::vector<std::string>& argv) -> CommandResult {
    CommandResult r;
    if (argv.empty()) {
        return r;
    }
    int fds[2];
    if (::pipe(fds) != 0) {
        return r;
    }
    std::vector<char*> args;
    for (const auto& a : argv) {
        args.push_back(const_cast<char*>(a.c_str()));
    }
    args.push_back(nullptr);
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(fds[0]);
        ::close(fds[1]);
        return r;
    }
    if (pid == 0) {
        ::dup2(fds[1], STDOUT_FILENO);
        ::dup2(fds[1], STDERR_FILENO);
        ::close(fds[0]);
        ::close(fds[1]);
        const int devNull = ::open("/dev/null", O_RDONLY);
        if (devNull >= 0) {
            ::dup2(devNull, STDIN_FILENO);
        }
        ::execv(args[0], args.data());
        ::_exit(127);
    }
    ::close(fds[1]);
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(fds[0], buf, sizeof(buf));
        if (n > 0) {
            r.output.append(buf, static_cast<size_t>(n));
        } else if (n == 0 || errno != EINTR) {
            break;
        }
    }
    ::close(fds[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    r.status = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}

auto loadFpga(std::string_view image, std::string_view tool, std::optional<std::string>* previous, const std::string& root, const CommandRunner& run)
    -> FpgaState {
    const std::string name(image);
    if (previous != nullptr) {
        *previous = std::nullopt;
    }
    FpgaState st = readFpgaState(root);
    if (st.image && st.applied && st.base.value_or(*st.image) == name) {
        return st;  // loaded already
    }
    std::vector<fs::path> models;
    std::error_code ec;
    for (const auto& m : fs::directory_iterator(path(root, "opt/redpitaya/fpga"), ec)) {
        if (m.is_directory(ec)) {
            models.push_back(m.path());
        }
    }
    if (!isImage(name, models)) {
        Json d = Json::object();
        d["image"] = name;
        throw CliError(Error{Exit::Param, "There is no FPGA image '" + name + "' in /opt/redpitaya/fpga", "", d});
    }
    // everyone who uses the board now, whatever image he needs: the load takes it from them
    std::vector<Holder> holders;
    for (auto& h : fpgaHolders(st, name, tool)) {
        if (h.kind != "fpga_image") {
            holders.push_back(std::move(h));
        }
    }
    for (const auto& h : st.locks) {
        if (h.details.at("subsystem").asString() != "board") {  // the board lock is in fpgaHolders already
            holders.push_back(h);
        }
    }
    if (!holders.empty()) {
        throwBusy(holders, st, name);
    }
    const auto lock = SubsystemLock::take("board", tool, root);
    const std::string script = path(root, "opt/redpitaya/sbin/overlay.sh").string();
    const CommandResult r = run({script, name});
    FpgaState after = readFpgaState(root);
    if (r.status != 0 || !after.image || !after.applied || after.base.value_or(*after.image) != name) {
        Json d = Json::object();
        d["image"] = name;
        d["exit_status"] = r.status;
        d["output"] = lastLines(r.output, 5);
        d["loaded"] = orNull(after.image);
        throw CliError(Error{Exit::Hw, "overlay.sh " + name + " did not load the image (exit status " + std::to_string(r.status) + ")" +
                                           (r.output.empty() ? std::string() : ": " + lastLines(r.output, 2)),
                             "Check /tmp/update_fpga.txt and dmesg; load it by hand: /opt/redpitaya/sbin/overlay.sh " + name, d});
    }
    if (previous != nullptr) {
        *previous = st.image;
    }
    return after;
}

auto fpgaStateJson(const FpgaState& st) -> Json {
    Json j = Json::object();
    j["image"] = orNull(st.image);
    j["base"] = orNull(st.base);
    j["custom"] = st.custom;
    j["applied"] = st.applied;
    j["md5"] = orNull(st.md5);
    j["loaded_at"] = orNull(st.loadedAt);
    if (st.webApp) {
        Json w = Json::object();
        w["id"] = orNull(st.webApp->id);
        w["title"] = orNull(st.webApp->title);
        w["since"] = st.webApp->since ? Json(*st.webApp->since) : Json();
        j["web_app"] = std::move(w);
    } else {
        j["web_app"] = Json();
    }
    j["scpi"] = st.scpi;
    j["streaming"] = st.streaming;
    j["lease"] = st.lease ? leaseJson(*st.lease, st.now) : Json();
    j["lease_is_yours"] = st.leaseIsCallers;
    Json locks = Json::array();
    for (const auto& h : st.locks) {
        Json x = h.details;
        x["message"] = h.message;
        locks.pushBack(std::move(x));
    }
    j["locks"] = std::move(locks);
    return j;
}

}  // namespace rp::cli::board
