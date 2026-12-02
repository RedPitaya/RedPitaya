/**
 * @brief Locks of the board's subsystems between console tools.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/locks.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/sysmacros.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "rp-cli/error.h"

namespace fs = std::filesystem;

namespace rp::cli::board {

namespace {

const std::vector<std::string> kSubsystems = {"fast_adc", "fast_dac", "dio", "slow_analog", "la", "board"};

auto lockDir(const std::string& root) -> fs::path {
    return fs::path(root) / "run/redpitaya/lock";
}

auto lockFile(const std::string& root, const std::string& name) -> fs::path {
    return lockDir(root) / (name + ".lock");
}

auto openLock(const std::string& root, const std::string& name) -> int {
    std::error_code ec;
    fs::create_directories(lockDir(root), ec);
    const int fd = ::open(lockFile(root, name).c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) {
        Json d = Json::object();
        d["file"] = lockFile(root, name).string();
        d["errno"] = errno;
        fail(Exit::Hw, "Cannot open the lock file " + lockFile(root, name).string() + ": " + std::strerror(errno), d, "Run the tool as root.");
    }
    return fd;
}

// "pid=..", "tool=..", "since=..", "args=.." of a lock file.
auto readInfo(const fs::path& file) -> std::map<std::string, std::string> {
    std::map<std::string, std::string> info;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq != std::string::npos) {
            info[line.substr(0, eq)] = line.substr(eq + 1);
        }
    }
    return info;
}

auto commandLine() -> std::string {
    std::ifstream in("/proc/self/cmdline", std::ios::binary);
    std::string args((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    while (!args.empty() && args.back() == '\0') {
        args.pop_back();
    }
    for (char& c : args) {
        c = c == '\0' || c == '\n' ? ' ' : c;
    }
    return args;
}

auto writeInfo(int fd, std::string_view tool) -> void {
    std::ostringstream s;
    s << "pid=" << ::getpid() << "\ntool=" << tool << "\nsince=" << std::time(nullptr) << "\nargs=" << commandLine() << "\n";
    const std::string text = s.str();
    if (::ftruncate(fd, 0) == 0 && ::lseek(fd, 0, SEEK_SET) == 0) {
        [[maybe_unused]] const auto n = ::write(fd, text.data(), text.size());
    }
}

auto clockTime(int64_t t) -> std::string {
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%H:%M:%S", &tm);
    return buf;
}

auto holderOf(const std::string& subsystem, const std::map<std::string, std::string>& info, std::optional<long> pidFromKernel) -> Holder {
    Holder h;
    h.kind = "tool";
    const auto get = [&](const char* k) -> std::string {
        const auto it = info.find(k);
        return it == info.end() ? std::string() : it->second;
    };
    const std::string tool = get("tool");
    std::string pid = get("pid");
    if (pidFromKernel) {
        pid = std::to_string(*pidFromKernel);
    }
    int64_t since = 0;
    try {
        since = std::stoll(get("since"));
    } catch (const std::exception&) {
    }
    h.message = "The " + subsystemTitle(subsystem).substr(4) + " is used by " + (tool.empty() ? std::string("another tool") : "'" + tool + "'") +
                (pid.empty() ? std::string() : " (pid " + pid + ")") + (since > 0 ? " since " + clockTime(since) : std::string());
    h.remedy = "Wait until it ends, or stop it" + (pid.empty() ? std::string() : ": kill " + pid);
    h.details["holder"] = "tool";
    h.details["subsystem"] = subsystem;
    h.details["tool"] = tool.empty() ? Json() : Json(tool);
    h.details["pid"] = pid.empty() ? Json() : Json(std::stoll(pid));
    h.details["since"] = since > 0 ? Json(since) : Json();
    h.details["args"] = get("args").empty() ? Json() : Json(get("args"));
    return h;
}

auto busy(const std::string& root, const std::string& subsystem, std::string_view wanted) -> void {
    Holder h = holderOf(subsystem, readInfo(lockFile(root, subsystem)), std::nullopt);
    if (subsystem != std::string(wanted)) {
        h.details["wanted"] = std::string(wanted);
    }
    Error e{Exit::Busy, h.message, h.remedy, h.details};
    Json list = Json::array();
    Json x = h.details;
    x["message"] = h.message;
    x["remedy"] = h.remedy;
    list.pushBack(std::move(x));
    e.details["holders"] = std::move(list);
    throw CliError(std::move(e));
}

}  // namespace

auto subsystems() -> const std::vector<std::string>& {
    return kSubsystems;
}

auto subsystemTitle(std::string_view name) -> std::string {
    if (name == "fast_adc") {
        return "the fast ADC (acquisition)";
    }
    if (name == "fast_dac") {
        return "the fast DAC (generator)";
    }
    if (name == "dio") {
        return "the DIO block (pins and LEDs)";  // singular: "... is used by"
    }
    if (name == "slow_analog") {
        return "the slow analog block (inputs and outputs)";
    }
    if (name == "la") {
        return "the logic analyzer";
    }
    if (name == "board") {
        return "the whole board (a reset or an FPGA load)";
    }
    return "the " + std::string(name);
}

auto SubsystemLock::take(std::string_view subsystem, std::string_view tool, const std::string& root) -> SubsystemLock {
    const std::string name(subsystem);
    if (std::find(kSubsystems.begin(), kSubsystems.end(), name) == kSubsystems.end()) {
        fail(Exit::Internal, "Unknown subsystem '" + name + "' for a lock");
    }
    SubsystemLock lock;
    const auto add = [&](const std::string& n, int op) -> bool {
        const int fd = openLock(root, n);
        if (::flock(fd, op | LOCK_NB) != 0) {
            ::close(fd);
            return false;
        }
        lock.m_fds.push_back(fd);
        if ((op & LOCK_EX) != 0) {
            writeInfo(fd, tool);
        }
        return true;
    };
    if (name == "board") {
        // every lock: nobody else may work on any part of the board
        for (const auto& n : kSubsystems) {
            if (!add(n, LOCK_EX)) {
                busy(root, n, name);  // the destructor of `lock` drops what was taken
            }
        }
        return lock;
    }
    if (!add("board", LOCK_SH)) {
        busy(root, "board", name);
    }
    if (!add(name, LOCK_EX)) {
        busy(root, name, name);
    }
    return lock;
}

SubsystemLock::SubsystemLock(SubsystemLock&& other) noexcept : m_fds(std::move(other.m_fds)) {
    other.m_fds.clear();
}

auto SubsystemLock::operator=(SubsystemLock&& other) noexcept -> SubsystemLock& {
    if (this != &other) {
        for (const int fd : m_fds) {
            ::close(fd);
        }
        m_fds = std::move(other.m_fds);
        other.m_fds.clear();
    }
    return *this;
}

SubsystemLock::~SubsystemLock() {
    for (const int fd : m_fds) {
        ::close(fd);
    }
}

auto lockHolders(const std::string& root) -> std::vector<Holder> {
    // /proc/locks of the kernel (the lock files are under `root`, the locks are always the
    // kernel's): "1: FLOCK  ADVISORY  WRITE 1234 b3:02:5678 0 EOF" - pid, major:minor:inode in hex
    // for the device. Reading it takes nothing, unlike trying to take the lock.
    std::map<std::string, std::pair<long, bool>> byFile;  // "maj:min:inode" -> pid, exclusive
    std::ifstream in("/proc/locks");
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream w(line);
        std::string id;
        std::string type;
        std::string advisory;
        std::string mode;
        long pid = 0;
        std::string dev;
        if (!(w >> id >> type) || type != "FLOCK" || !(w >> advisory >> mode >> pid >> dev)) {
            continue;  // POSIX locks, "->" waiters
        }
        auto& entry = byFile[dev];
        if (mode == "WRITE" || entry.first == 0) {
            entry = {pid, mode == "WRITE"};
        }
    }
    const auto key = [](const struct stat& st) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%02x:%02x:%lu", major(st.st_dev), minor(st.st_dev), static_cast<unsigned long>(st.st_ino));
        return std::string(buf);
    };
    std::vector<Holder> holders;
    for (const auto& name : kSubsystems) {
        struct stat st {};
        if (::stat(lockFile(root, name).c_str(), &st) != 0) {
            continue;
        }
        const auto it = byFile.find(key(st));
        if (it == byFile.end() || !it->second.second) {
            continue;  // free, or only shared (board while a subsystem is taken)
        }
        holders.push_back(holderOf(name, readInfo(lockFile(root, name)), it->second.first));
    }
    // the whole board taken: its taker holds every lock, one line says it
    const auto whole = std::find_if(holders.begin(), holders.end(), [](const Holder& h) { return h.details.at("subsystem").asString() == "board"; });
    if (whole != holders.end()) {
        return {*whole};
    }
    return holders;
}

}  // namespace rp::cli::board
