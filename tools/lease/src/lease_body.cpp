/**
 * @brief The actions of the lease tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "lease_body.h"

#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "rp-cli/error.h"
#include "rp-cli/lease.h"

namespace lease {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::Json;

namespace {

auto clockTime(int64_t t) -> std::string {
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

// "root from 192.168.1.5" over ssh, else "root on rp-f0f140".
auto defaultOwner() -> std::string {
    const char* user = std::getenv("USER");
    std::string owner = user != nullptr && *user != 0 ? user : "root";
    if (const char* ssh = std::getenv("SSH_CLIENT"); ssh != nullptr && *ssh != 0) {
        std::string from(ssh);
        return owner + " from " + from.substr(0, from.find(' '));
    }
    char host[256] = {};
    ::gethostname(host, sizeof(host) - 1);
    return owner + " on " + host;
}

auto requireTtl(const rp::cli::Values& values, const char* form) -> int64_t {
    if (!values.has("ttl")) {
        Json d = Json::object();
        d["option"] = "ttl";
        fail(Exit::Param, std::string("--ttl is needed with ") + form, d, "Give the length of the lease, e.g. --ttl 10min (a bare number is seconds).");
    }
    return static_cast<int64_t>(std::llround(values.get<rp::cli::Duration>("ttl").seconds()));
}

auto setState(rp::cli::Output& out, const LeaseFields::State& s, const std::optional<board::LeaseInfo>& lease, int64_t now) -> void {
    if (!lease) {
        for (const auto& f : {s.owner, s.client, s.purpose, s.since, s.until, s.active, s.remainingS}) {
            out.set(f, Json());
        }
        return;
    }
    const Json j = board::leaseJson(*lease, now);
    out.set(s.owner, j.at("owner"));
    out.set(s.client, j.at("client"));
    out.set(s.purpose, j.at("purpose"));
    out.set(s.since, j.at("since"));
    out.set(s.until, j.at("until"));
    out.set(s.active, j.at("active"));
    out.set(s.remainingS, j.at("remaining_s"));
}

auto describe(const board::LeaseInfo& l) -> std::string {
    std::string s = l.owner;
    if (!l.client.empty()) {
        s += " (" + l.client + ")";
    }
    if (!l.purpose.empty()) {
        s += " for '" + l.purpose + "'";
    }
    return s;
}

}  // namespace

auto run(const LeaseTool& tool, const rp::cli::Values& values, rp::cli::Output& out, const std::string& root) -> int {
    const LeaseFields& f = tool.fields;
    const std::string& action = values.action();
    const std::string token = board::callerLeaseToken();
    const int64_t now = static_cast<int64_t>(std::time(nullptr));

    if (action == "show") {
        const auto lease = board::readLease(root);
        out.set(f.showLeased, lease.has_value());
        setState(out, f.show, lease, now);
        if (!out.isJson()) {
            if (!lease) {
                std::fprintf(out.text(), "Not leased\n");
            } else if (lease->until > now) {
                std::fprintf(out.text(), "Leased by %s until %s (%lld s left)%s\n", describe(*lease).c_str(), clockTime(lease->until).c_str(),
                             static_cast<long long>(lease->until - now), board::isLeaseToken(token, root) ? ", yours" : "");
            } else {
                std::fprintf(out.text(), "Not leased (the lease of %s ended at %s)\n", describe(*lease).c_str(), clockTime(lease->until).c_str());
            }
        }
        return 0;
    }
    if (action == "take") {
        const auto taken = board::takeLease(values.getOr<std::string>("owner", defaultOwner()), values.getOr<std::string>("client", ""),
                                            values.getOr<std::string>("purpose", ""), requireTtl(values, "--take"), token, root, now);
        out.set(f.takeToken, taken.token);
        out.set(f.takeTakenOver, taken.takenOver ? board::leaseJson(*taken.takenOver, now) : Json());
        setState(out, f.take, taken.lease, now);
        if (taken.takenOver) {
            Json d = board::leaseJson(*taken.takenOver, now);
            out.warn("Took over the expired lease of " + describe(*taken.takenOver) + " (it ended at " + clockTime(taken.takenOver->until) + ")", d);
        }
        if (!out.isJson()) {
            std::fprintf(out.text(), "%s\n", taken.token.c_str());  // alone on stdout: export RP_LEASE_TOKEN=$(lease --take ...)
            out.info("Leased by " + describe(taken.lease) + " until " + clockTime(taken.lease.until) + "; pass the token in RP_LEASE_TOKEN");
        }
        return 0;
    }
    if (action == "renew") {
        const auto lease = board::renewLease(requireTtl(values, "--renew"), token, root, now);
        out.set(f.renewUntil, lease.until);
        out.set(f.renewRemainingS, lease.until - now);
        if (!out.isJson()) {
            std::fprintf(out.text(), "Leased until %s\n", clockTime(lease.until).c_str());
        }
        return 0;
    }
    if (action == "release") {
        const bool released = board::releaseLease(token, root);
        out.set(f.releaseReleased, released);
        if (!out.isJson()) {
            std::fprintf(out.text(), "%s\n", released ? "Released" : "Not leased");
        }
        return 0;
    }
    if (action == "break") {
        if (!values.has("reason") || values.get<std::string>("reason").empty()) {
            Json d = Json::object();
            d["option"] = "reason";
            fail(Exit::Param, "--reason is needed with --break", d, "Say why the lease is taken away, e.g. --reason \"the agent hung\".");
        }
        const std::string reason = values.get<std::string>("reason");
        const auto broken = board::breakLease(reason, root);
        out.set(f.breakBroken, broken ? board::leaseJson(*broken, now) : Json());
        out.set(f.breakReason, reason);
        if (!out.isJson()) {
            std::fprintf(out.text(), "%s\n", broken ? ("Broke the lease of " + describe(*broken)).c_str() : "Not leased");
        }
        return 0;
    }
    rp::cli::fail(Exit::Internal, "Unhandled action '" + action + "'");
}

}  // namespace lease
