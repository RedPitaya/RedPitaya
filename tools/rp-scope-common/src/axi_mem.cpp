/**
 * @brief The reserved DMA memory between rp-generate --axi and rp-acquire --axi (see axi_mem.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "axi_mem.h"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>

#include "rp-cli/error.h"
#include "rp-cli/locks.h"

namespace rp::scope {

using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;

namespace {

auto hex(uint32_t v) -> std::string {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return buf;
}

auto mib(uint64_t bytes) -> std::string {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3g MiB", static_cast<double>(bytes) / (1 << 20));
    return buf;
}

// The free pieces of the region outside `used`, low to high.
auto freePieces(const AxiRegion& region, std::vector<AxiUse> used) -> std::vector<std::pair<uint64_t, uint64_t>> {
    std::sort(used.begin(), used.end(), [](const AxiUse& a, const AxiUse& b) { return a.start < b.start; });
    const uint64_t end = static_cast<uint64_t>(region.start) + region.size;
    std::vector<std::pair<uint64_t, uint64_t>> pieces;
    uint64_t at = region.start;
    for (const auto& u : used) {
        const uint64_t s = std::max<uint64_t>(u.start, region.start);
        const uint64_t e = std::min<uint64_t>(u.end, end);
        if (e <= s) {
            continue;  // outside the region
        }
        if (s > at) {
            pieces.emplace_back(at, s);
        }
        at = std::max(at, e);
    }
    if (end > at) {
        pieces.emplace_back(at, end);
    }
    return pieces;
}

}  // namespace

auto axiInUse(Hw& api, const std::string& root, int skipOutput, bool acquisition) -> std::vector<AxiUse> {
    rp_axi_range_t ranges[RP_AXI_MAX_RANGES];
    uint32_t count = RP_AXI_MAX_RANGES;
    const int rc = api.AxiGetUsedRanges(ranges, &count);
    if (rc != RP_OK) {
        Json d = Json::object();
        d["call"] = "rp_AxiGetUsedRanges";
        d["rp_code"] = rc;
        fail(Exit::Hw, "Cannot read from the FPGA which part of the DMA memory is in use", d);
    }
    bool adcHeld = false;
    if (!acquisition) {
        for (const auto& h : rp::cli::board::lockHolders(root)) {
            const Json* sub = h.details.find("subsystem");
            adcHeld = adcHeld || (sub != nullptr && sub->isString() && (sub->asString() == "fast_adc" || sub->asString() == "board"));
        }
    }
    std::vector<AxiUse> used;
    for (uint32_t i = 0; i < count; ++i) {
        AxiUse u;
        u.generator = ranges[i].user == RP_AXI_USER_GEN;
        u.channel = static_cast<int>(ranges[i].channel) + 1;
        u.start = ranges[i].start;
        u.end = ranges[i].end;
        if (u.generator ? u.channel == skipOutput : (acquisition || !adcHeld)) {
            continue;
        }
        used.push_back(u);
    }
    return used;
}

auto axiPlace(const AxiRegion& region, const std::vector<AxiUse>& used, uint64_t bytes, uint32_t align, bool fromTop) -> std::optional<uint32_t> {
    const uint64_t mask = align > 1 ? align - 1 : 0;
    auto pieces = freePieces(region, used);
    if (fromTop) {
        std::reverse(pieces.begin(), pieces.end());
    }
    for (const auto& [s, e] : pieces) {
        if (fromTop) {
            if (e < bytes) {
                continue;
            }
            const uint64_t at = (e - bytes) & ~mask;
            if (at >= s) {
                return static_cast<uint32_t>(at);
            }
        } else {
            const uint64_t at = (s + mask) & ~mask;
            if (at + bytes <= e) {
                return static_cast<uint32_t>(at);
            }
        }
    }
    return std::nullopt;
}

auto axiLargestFree(const AxiRegion& region, const std::vector<AxiUse>& used) -> uint64_t {
    uint64_t best = 0;
    for (const auto& [s, e] : freePieces(region, used)) {
        best = std::max(best, e - s);
    }
    return best;
}

auto axiUseName(const AxiUse& use) -> std::string {
    return std::string(use.generator ? "output " : "input ") + std::to_string(use.channel) + " at " + hex(use.start) + "-" + hex(use.end) + " (" +
           mib(static_cast<uint64_t>(use.end) - use.start) + ")";
}

auto axiNoRoom(uint64_t bytes, const AxiRegion& region, const std::vector<AxiUse>& used, const char* option) -> void {
    Json d = Json::object();
    d["option"] = option;
    d["bytes"] = bytes;
    d["region_start"] = static_cast<uint64_t>(region.start);
    d["region_size"] = static_cast<uint64_t>(region.size);
    d["largest_free"] = axiLargestFree(region, used);
    Json list = Json::array();
    std::string names;
    std::vector<int> outputs;
    for (const auto& u : used) {
        Json one = Json::object();
        one["user"] = u.generator ? "output" : "input";
        one["channel"] = static_cast<uint64_t>(u.channel);
        one["start"] = static_cast<uint64_t>(u.start);
        one["end"] = static_cast<uint64_t>(u.end);
        list.pushBack(one);
        names += (names.empty() ? "" : ", ") + axiUseName(u);
        if (u.generator) {
            outputs.push_back(u.channel);
        }
    }
    d["in_use"] = list;
    std::string remedy;
    if (!outputs.empty()) {
        remedy = "An output plays from the DMA memory: stop it with rp-generate --stop --channel " +
                 (outputs.size() > 1 ? std::string("all") : std::to_string(outputs.front())) + ", or ask for less.";
    } else {
        remedy = "Wait for the acquisition to end, or ask for less.";
    }
    fail(Exit::Busy, mib(bytes) + " of the DMA memory do not fit next to what is in use (" + names + "); the largest free piece is " +
                         mib(axiLargestFree(region, used)),
         d, remedy);
}

AxiMemLock::AxiMemLock(const std::string& root) {
    const auto dir = std::filesystem::path(root) / "run/redpitaya/lock";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::string path = (dir / "axi_mem.lock").string();
    m_fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (m_fd < 0) {
        Json d = Json::object();
        d["path"] = path;
        fail(Exit::Io, "Cannot open " + path, d);
    }
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (::flock(m_fd, LOCK_EX | LOCK_NB) != 0) {
        if (std::chrono::steady_clock::now() > until) {
            ::close(m_fd);
            m_fd = -1;
            Json d = Json::object();
            d["path"] = path;
            fail(Exit::Busy, "Another tool is choosing its part of the DMA memory for more than 2 s", d, "Try again.");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

AxiMemLock::~AxiMemLock() {
    if (m_fd >= 0) {
        ::close(m_fd);  // drops the flock
    }
}

}  // namespace rp::scope
