/**
 * @brief The lease of a board.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/lease.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "rp-cli/error.h"

namespace fs = std::filesystem;

namespace rp::cli::board {

namespace {

auto dir(const std::string& root) -> fs::path {
    return fs::path(root) / "run/redpitaya";
}

auto nowOr(int64_t now) -> int64_t {
    return now != 0 ? now : static_cast<int64_t>(std::time(nullptr));
}

// The lease files are changed by one process at a time.
class FileLock {
   public:
    explicit FileLock(const std::string& root) {
        std::error_code ec;
        fs::create_directories(dir(root), ec);
        m_fd = ::open((dir(root) / "lease.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (m_fd < 0 || ::flock(m_fd, LOCK_EX) != 0) {
            Json d = Json::object();
            d["errno"] = errno;
            fail(Exit::Hw, std::string("Cannot lock the lease file: ") + std::strerror(errno), d, "Run the tool as root.");
        }
    }
    ~FileLock() {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
    }
    FileLock(const FileLock&) = delete;
    auto operator=(const FileLock&) -> FileLock& = delete;

   private:
    int m_fd = -1;
};

// One value per line: newlines in a value would break the format.
auto oneLine(std::string s) -> std::string {
    for (char& c : s) {
        c = c == '\n' || c == '\r' ? ' ' : c;
    }
    return s;
}

auto writeFile(const fs::path& path, const std::string& text, mode_t mode) -> void {
    const fs::path tmp = path.string() + ".new";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    bool ok = fd >= 0;
    if (ok) {
        ::fchmod(fd, mode);  // also when the file was there with other rights
        ok = ::write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size());
        ok = ::close(fd) == 0 && ok;
    }
    if (!ok || ::rename(tmp.c_str(), path.c_str()) != 0) {
        const int err = errno;
        ::unlink(tmp.c_str());
        Json d = Json::object();
        d["file"] = path.string();
        d["errno"] = err;
        fail(Exit::Hw, "Cannot write " + path.string() + ": " + std::strerror(err), d, "Run the tool as root.");
    }
}

auto readToken(const std::string& root) -> std::string {
    std::ifstream in(dir(root) / "lease.token");
    std::string token;
    std::getline(in, token);
    return token;
}

auto newToken() -> std::string {
    unsigned char bytes[16];
    size_t got = 0;
    while (got < sizeof(bytes)) {
        const ssize_t n = ::getrandom(bytes + got, sizeof(bytes) - got, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            fail(Exit::Hw, std::string("No random numbers for the lease token: ") + std::strerror(errno));
        }
        got += static_cast<size_t>(n);
    }
    std::string hex;
    char buf[3];
    for (const unsigned char b : bytes) {
        std::snprintf(buf, sizeof(buf), "%02x", b);
        hex += buf;
    }
    return hex;
}

auto writeLease(const std::string& root, const LeaseInfo& l, const std::string& token) -> void {
    std::ostringstream s;
    s << "owner=" << oneLine(l.owner) << "\nclient=" << oneLine(l.client) << "\npurpose=" << oneLine(l.purpose) << "\nsince=" << l.since << "\nuntil=" << l.until << "\n";
    writeFile(dir(root) / "lease.token", token + "\n", 0600);  // first: a reader never sees a lease without its token
    writeFile(dir(root) / "lease", s.str(), 0644);
}

auto removeLease(const std::string& root) -> void {
    std::error_code ec;
    fs::remove(dir(root) / "lease", ec);
    fs::remove(dir(root) / "lease.token", ec);
}

auto checkTtl(int64_t ttl) -> void {
    if (ttl < 1 || ttl > kLeaseMaxTtl) {
        Json d = Json::object();
        d["option"] = "ttl";
        d["value"] = std::to_string(ttl);
        d["range"]["min"] = 1;
        d["range"]["max"] = kLeaseMaxTtl;
        fail(Exit::Range, "Value " + std::to_string(ttl) + " of --ttl is out of range [1.." + std::to_string(kLeaseMaxTtl) + "]", d);
    }
}

auto clockTime(int64_t t) -> std::string {
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

auto describeOwner(const LeaseInfo& l) -> std::string {
    std::string s = l.owner.empty() ? std::string("someone") : l.owner;
    if (!l.client.empty()) {
        s += " (" + l.client + ")";
    }
    return s;
}

}  // namespace

auto leaseAsHolder(const LeaseInfo& l, int64_t now) -> Holder {
    now = nowOr(now);
    Holder h;
    h.kind = "lease";
    h.message = "The board is leased by " + describeOwner(l) + " until " + clockTime(l.until) + (l.purpose.empty() ? std::string() : " for '" + l.purpose + "'");
    h.remedy = "Wait until then, or ask the owner to release it (lease --release); lease --break --reason ... takes it away";
    h.details = leaseJson(l, now);
    h.details["holder"] = "lease";
    return h;
}

namespace {

[[noreturn]] auto failBusy(const Holder& h) -> void {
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

auto readLease(const std::string& root) -> std::optional<LeaseInfo> {
    std::ifstream in(dir(root) / "lease");
    if (!in) {
        return std::nullopt;
    }
    LeaseInfo l;
    std::string line;
    bool any = false;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        const std::string key = line.substr(0, eq);
        const std::string value = line.substr(eq + 1);
        any = true;
        try {
            if (key == "owner") {
                l.owner = value;
            } else if (key == "client") {
                l.client = value;
            } else if (key == "purpose") {
                l.purpose = value;
            } else if (key == "since") {
                l.since = std::stoll(value);
            } else if (key == "until") {
                l.until = std::stoll(value);
            }
        } catch (const std::exception&) {
        }
    }
    return any ? std::optional<LeaseInfo>(l) : std::nullopt;
}

auto isLeaseToken(const std::string& token, const std::string& root) -> bool {
    return !token.empty() && token == readToken(root);
}

auto callerLeaseToken() -> std::string {
    const char* t = std::getenv(kLeaseTokenEnv);
    return t != nullptr ? t : "";
}

auto takeLease(const std::string& owner, const std::string& client, const std::string& purpose, int64_t ttl, const std::string& callerToken,
               const std::string& root, int64_t now) -> LeaseTaken {
    checkTtl(ttl);
    now = nowOr(now);
    const FileLock guard(root);
    LeaseTaken r;
    const auto current = readLease(root);
    std::string token;
    if (current && isLeaseToken(callerToken, root)) {
        token = callerToken;  // the caller's own lease: taken again
    } else if (current && current->until > now) {
        failBusy(leaseAsHolder(*current, now));
    } else {
        token = newToken();
        r.takenOver = current;  // expired, or nullopt
    }
    r.lease = LeaseInfo{owner, client, purpose, now, now + ttl};
    if (current && token == callerToken) {
        r.lease.since = current->since;
    }
    writeLease(root, r.lease, token);
    r.token = token;
    return r;
}

auto renewLease(int64_t ttl, const std::string& callerToken, const std::string& root, int64_t now) -> LeaseInfo {
    checkTtl(ttl);
    now = nowOr(now);
    const FileLock guard(root);
    auto current = readLease(root);
    if (!current) {
        fail(Exit::Param, "There is no lease to renew", Json::object(), "Take one: lease --take --ttl SECONDS");
    }
    if (!isLeaseToken(callerToken, root)) {
        if (current->until > now) {
            failBusy(leaseAsHolder(*current, now));
        }
        fail(Exit::Param, "The lease on the board is not yours (" + std::string(kLeaseTokenEnv) + " does not match)", Json::object(), "Take a new one: lease --take --ttl SECONDS");
    }
    current->until = now + ttl;
    writeLease(root, *current, callerToken);
    return *current;
}

auto releaseLease(const std::string& callerToken, const std::string& root) -> bool {
    const FileLock guard(root);
    if (!readLease(root)) {
        return false;
    }
    if (!isLeaseToken(callerToken, root)) {
        fail(Exit::Param, "The lease on the board is not yours (" + std::string(kLeaseTokenEnv) + " does not match)", Json::object(),
             "Only its owner releases a lease; lease --break --reason ... takes it away");
    }
    removeLease(root);
    return true;
}

auto breakLease(const std::string& reason, const std::string& root) -> std::optional<LeaseInfo> {
    const FileLock guard(root);
    const auto current = readLease(root);
    removeLease(root);
    if (current) {
        ::syslog(LOG_WARNING, "rp-cli: the lease of %s (%s) until %lld was broken: %s", current->owner.c_str(), current->purpose.c_str(),
                 static_cast<long long>(current->until), reason.c_str());
    }
    return current;
}

auto leaseHolder(const std::string& callerToken, const std::string& root, int64_t now) -> std::optional<Holder> {
    now = nowOr(now);
    const auto current = readLease(root);
    if (!current || current->until <= now || isLeaseToken(callerToken, root)) {
        return std::nullopt;
    }
    return leaseAsHolder(*current, now);
}

auto leaseJson(const LeaseInfo& l, int64_t now) -> Json {
    now = nowOr(now);
    Json j = Json::object();
    j["owner"] = l.owner;
    j["client"] = l.client.empty() ? Json() : Json(l.client);
    j["purpose"] = l.purpose.empty() ? Json() : Json(l.purpose);
    j["since"] = l.since;
    j["until"] = l.until;
    j["active"] = l.until > now;
    j["remaining_s"] = l.until > now ? l.until - now : 0;
    return j;
}

}  // namespace rp::cli::board
