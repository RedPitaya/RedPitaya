/**
 * @brief The body of rp-board-check.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "check_body.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

#include "rp-cli/error.h"
#include "rp-cli/fpga.h"
#include "rp-cli/json.h"
#include "rp-cli/lease.h"

namespace boardcheck {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::Json;

namespace {

auto utcNow() -> std::string {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
    gmtime_r(&t, &tm);
    char b[32];
    std::strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

// The token of the lease owner for this one call: into RP_LEASE_TOKEN, the file removed.
auto takeToken(const std::string& path) -> void {
    std::ifstream in(path);
    if (in) {
        std::string token;
        std::getline(in, token);
        if (!token.empty()) {
            ::setenv(board::kLeaseTokenEnv, token.c_str(), 1);
        }
    }
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

auto writeReport(const std::string& path, const Json& result) -> void {
    const std::string tmp = path + ".part";
    {
        std::ofstream o(tmp, std::ios::trunc);
        o << rp::cli::toString(result) << "\n";
        if (!o) {
            rp::cli::fail(Exit::Io, "Can not write " + tmp);
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        rp::cli::fail(Exit::Io, "Can not write " + path + ": " + ec.message());
    }
}

}  // namespace

auto run(const Check& c, const rp::cli::Values& v, rp::cli::Output& out, const std::string& root) -> int {
    if (!v.has("image") || v.get<std::string>("image").empty()) {
        Json d = Json::object();
        d["option"] = "image";
        rp::cli::fail(Exit::Param, "--image is missing: the FPGA image the caller loads", d, "e.g. --image stream_app");
    }
    if (v.has("token_file")) {
        takeToken(v.get<std::string>("token_file"));
    }
    const std::string needed = v.get<std::string>("image");
    const std::string who = v.get<std::string>("for");
    const auto st = board::readFpgaState(root);
    std::vector<board::Holder> holders;
    // the image is the caller's business (it loads its own); everyone else counts
    for (auto& h : board::fpgaHolders(st, needed, who)) {
        if (h.kind != "fpga_image") {
            holders.push_back(std::move(h));
        }
    }
    for (const auto& h : st.locks) {
        if (h.details.at("subsystem").asString() != "board") {  // the whole-board lock is in fpgaHolders
            holders.push_back(h);
        }
    }
    out.set(c.free, holders.empty());
    out.set(c.image, st.image ? Json(*st.image) : Json());
    out.set(c.needed, needed);
    out.set(c.forName, who);
    out.set(c.time, utcNow());
    out.result()["holders"] = Json::array();
    for (size_t i = 0; i < holders.size(); ++i) {
        out.set(c.hKind, {i}, holders[i].kind);
        out.set(c.hMessage, {i}, holders[i].message);
        out.set(c.hRemedy, {i}, holders[i].remedy);
        out.set(c.hDetails, {i}, holders[i].details);
    }
    if (v.has("report")) {
        writeReport(v.get<std::string>("report"), out.result());
    }
    if (!holders.empty()) {
        Json d = Json::object();
        d["holders"] = out.result().at("holders");
        rp::cli::fail(Exit::Busy, holders.front().message + ": " + who + " can not take the FPGA", d, holders.front().remedy);
    }
    if (!out.isJson()) {
        std::fprintf(out.text(), "free: %s can load '%s'\n", who.c_str(), needed.c_str());
    }
    return 0;
}

}  // namespace boardcheck
