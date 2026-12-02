/**
 * @brief profiles --status: who holds the board.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "status.h"

#include <cstdio>
#include <ctime>

#include "rp-cli/fpga.h"
#include "rp-cli/lease.h"

namespace profiles {

namespace board = rp::cli::board;
using rp::cli::Json;

namespace {

auto clockTime(int64_t t, const char* format) -> std::string {
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), format, &tm);
    return buf;
}

auto orNull(const std::optional<std::string>& v) -> Json {
    return v ? Json(*v) : Json();
}

auto holderList(const std::vector<board::Holder>& holders) -> Json {
    Json list = Json::array();
    for (const auto& h : holders) {
        Json x = h.details;
        x["message"] = h.message;
        x["remedy"] = h.remedy;
        list.pushBack(std::move(x));
    }
    return list;
}

auto printText(std::FILE* f, const board::FpgaState& st, const std::vector<board::Holder>& holders) -> void {
    std::string image = "none";
    if (st.image) {
        image = *st.image + (st.applied ? " (applied)" : " (not applied)");
        if (st.custom) {
            image += ", a custom image" + (st.md5 ? " md5 " + *st.md5 : std::string());
        }
    }
    std::fprintf(f, "FPGA image:  %s\n", image.c_str());
    std::string web = "none";
    if (st.webApp) {
        web = st.webApp->title && st.webApp->id ? *st.webApp->title + " (" + *st.webApp->id + ")" : st.webApp->id.value_or("a web application (name not known)");
        if (st.webApp->since) {
            web += " since " + clockTime(*st.webApp->since, "%H:%M:%S");
        }
    }
    std::fprintf(f, "Web app:     %s\n", web.c_str());
    std::fprintf(f, "SCPI server: %s\n", st.scpi ? "running" : "stopped");
    std::fprintf(f, "Streaming:   %s\n", st.streaming ? "running" : "stopped");
    std::string lease = "none";
    if (st.lease && st.lease->until > st.now) {
        lease = st.lease->owner + (st.lease->client.empty() ? std::string() : " (" + st.lease->client + ")") +
                (st.lease->purpose.empty() ? std::string() : " for '" + st.lease->purpose + "'") + " until " + clockTime(st.lease->until, "%Y-%m-%d %H:%M:%S") + " (" +
                std::to_string(st.lease->until - st.now) + " s left)" + (st.leaseIsCallers ? ", yours" : "");
    } else if (st.lease) {
        lease = "none (the lease of " + st.lease->owner + " ended at " + clockTime(st.lease->until, "%Y-%m-%d %H:%M:%S") + ")";
    }
    std::fprintf(f, "Lease:       %s\n", lease.c_str());
    if (st.locks.empty()) {
        std::fprintf(f, "Locks:       none\n");
    }
    for (size_t i = 0; i < st.locks.size(); ++i) {
        std::fprintf(f, "%s%s\n", i == 0 ? "Locks:       " : "             ", st.locks[i].message.c_str());
    }
    std::fprintf(f, "For v0.94:   %s\n", holders.empty() ? "free" : ("busy: " + holders.front().message).c_str());
}

}  // namespace

auto statusAction(const Profiles& profiles, rp::cli::Output& out, const std::string& root) -> int {
    const auto& f = profiles.fields.status;
    const board::FpgaState st = board::readFpgaState(root);
    const auto holders = board::fpgaHolders(st, "v0.94", "a tool that needs v0.94");
    if (!out.isJson()) {
        printText(out.text(), st, holders);
        return 0;
    }
    out.set(f.image, orNull(st.image));
    out.set(f.base, orNull(st.base));
    out.set(f.md5, orNull(st.md5));
    out.set(f.loadedAt, orNull(st.loadedAt));
    out.set(f.custom, st.custom);
    out.set(f.applied, st.applied);
    out.set(f.webRunning, st.webApp.has_value());
    out.set(f.webId, st.webApp ? orNull(st.webApp->id) : Json());
    out.set(f.webTitle, st.webApp ? orNull(st.webApp->title) : Json());
    out.set(f.webSince, st.webApp && st.webApp->since ? Json(*st.webApp->since) : Json());
    out.set(f.scpi, st.scpi);
    out.set(f.streaming, st.streaming);
    if (st.lease) {
        const Json l = board::leaseJson(*st.lease, st.now);
        out.set(f.leaseOwner, l.at("owner"));
        out.set(f.leaseClient, l.at("client"));
        out.set(f.leasePurpose, l.at("purpose"));
        out.set(f.leaseSince, l.at("since"));
        out.set(f.leaseUntil, l.at("until"));
        out.set(f.leaseActive, l.at("active"));
        out.set(f.leaseRemainingS, l.at("remaining_s"));
    } else {
        for (const auto& r : {f.leaseOwner, f.leaseClient, f.leasePurpose, f.leaseSince, f.leaseUntil, f.leaseActive, f.leaseRemainingS}) {
            out.set(r, Json());
        }
    }
    out.set(f.leaseYours, st.leaseIsCallers);
    out.set(f.locks, holderList(st.locks));
    out.set(f.free, holders.empty());
    out.set(f.holders, holderList(holders));
    return 0;
}

}  // namespace profiles
