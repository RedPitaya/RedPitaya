/**
 * @brief The new form of monitor (rp-cli).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "monitor_body.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "ams_channels.h"
#include "ams_readers.h"
#include "devmem.h"
#include "legacy.h"
#include "rp-cli/error.h"
#include "rp-cli/help.h"
#include "rp-cli/lease.h"
#include "rp-cli/rp_codes.h"
#include "rp.h"
#include "rp_hw-profiles.h"

namespace monitor {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;

namespace {

std::string g_leaseRoot = "/";

// --write and --sdac change the board: another owner's active lease gives E_BUSY. The FPGA image
// and the locks are not checked (monitor is a low-level tool; user decision 2026-12-09).
auto checkLease() -> void {
    if (auto h = board::leaseHolder(board::callerLeaseToken(), g_leaseRoot)) {
        Json d = h->details;
        Json x = h->details;
        x["message"] = h->message;
        x["remedy"] = h->remedy;
        Json list = Json::array();
        list.pushBack(std::move(x));
        d["holders"] = std::move(list);
        throw rp::cli::CliError(rp::cli::Error{rp::cli::Exit::Busy, h->message, h->remedy, std::move(d)});
    }
}

// The old form of an action ("-ams") with its arguments, run by the old code.
auto runLegacy(std::vector<std::string> args) -> int {
    args.insert(args.begin(), "monitor");
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    std::fflush(stdout);
    const int code = legacyMain(static_cast<int>(args.size()), argv.data());
    std::fflush(stdout);
    std::fflush(stderr);
    return code;
}

auto hex(uint32_t v) -> std::string {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08x", v);
    return buf;
}

auto detailsOf(const char* key, const Json& value) -> Json {
    Json d = Json::object();
    d[key] = value;
    return d;
}

// librp maps the registers; released after the action, on every ending
auto initApi(rp::cli::Output& out) -> void {
    RP_CLI_TRY(rp_InitReset(false));
    out.onCleanup("release librp", [] { rp_Release(); });
}

// --read, --write: one 4-byte aligned window inside one page of /dev/mem
auto checkWindow(uint32_t address, uint32_t count) -> void {
    if (address % 4 != 0) {
        fail(Exit::Param, "The address " + hex(address) + " is not 4-byte aligned", detailsOf("address", Json(static_cast<uint64_t>(address))),
             "Registers are 32-bit words: give an address that is a multiple of 4.");
    }
    const uint64_t end = static_cast<uint64_t>(address % kPageSize) + 4ull * count;
    if (end > kPageSize) {
        Json d = Json::object();
        d["address"] = static_cast<uint64_t>(address);
        d["count"] = static_cast<uint64_t>(count);
        d["page_end"] = static_cast<uint64_t>((address / kPageSize + 1) * static_cast<uint64_t>(kPageSize));
        fail(Exit::Range, "The words from " + hex(address) + " on cross the end of its 4 KiB page", d,
             "Read at most " + std::to_string((kPageSize - address % kPageSize) / 4) + " words from this address, or read the next page separately.");
    }
}

// The page of `address` mapped from /dev/mem; unmapped and closed in the destructor.
class Window {
   public:
    explicit Window(uint32_t address) {
        MemPort& port = memPort();
        m_fd = port.open();
        if (m_fd == -1) {
            const int e = errno;
            fail(Exit::Hw, std::string("Cannot open /dev/mem: ") + std::strerror(e), detailsOf("errno", Json(static_cast<int64_t>(e))), "Run monitor as root.");
        }
        m_base = address & ~(kPageSize - 1);
        m_map = port.map(m_fd, m_base, kPageSize);
        if (m_map == reinterpret_cast<void*>(-1)) {
            const int e = errno;
            port.close(m_fd);
            Json d = Json::object();
            d["address"] = static_cast<uint64_t>(address);
            d["errno"] = static_cast<int64_t>(e);
            fail(Exit::Hw, "Cannot map " + hex(m_base) + " of /dev/mem: " + std::strerror(e), d, "Check the address: it must be in the physical memory map of the Zynq.");
        }
    }
    ~Window() {
        memPort().unmap(m_map, kPageSize);
        memPort().close(m_fd);
    }
    Window(const Window&) = delete;
    auto operator=(const Window&) -> Window& = delete;

    auto word(uint32_t address) -> volatile uint32_t* { return reinterpret_cast<volatile uint32_t*>(static_cast<char*>(m_map) + (address - m_base)); }

   private:
    int m_fd = -1;
    uint32_t m_base = 0;
    void* m_map = nullptr;
};

auto actionAms(const MonitorFields& f, rp::cli::Output& out) -> int {
    initApi(out);
    const auto descriptions = buildDescriptions();
    const auto& names = amsNames();
    std::vector<std::string> failed;
    for (size_t i = 0; i < readFunctions.size(); ++i) {
        float value = 0;
        uint32_t raw = 0;
        const bool ok = readFunctions[i](value, raw);
        out.set(f.amsId, {i}, static_cast<uint64_t>(i));
        out.set(f.amsName, {i}, names[i]);
        out.set(f.amsDescription, {i}, descriptions[i]);
        out.set(f.amsValue, {i}, ok ? Json(rp::cli::floatToDouble(value)) : Json());
        out.set(f.amsUnit, {i}, i == static_cast<size_t>(AmsChannel::Temp) ? "C" : "V");
        out.set(f.amsRaw, {i}, ok ? Json(static_cast<uint64_t>(raw)) : Json());
        out.set(f.amsOk, {i}, ok);
        if (!ok) {
            failed.push_back(names[i]);
        }
    }
    if (!failed.empty()) {
        Json list = Json::array();
        for (const auto& n : failed) {
            list.pushBack(n);
        }
        out.warn("Some AMS channels could not be read (null in the result)", detailsOf("channels", list));
    }
    return 0;
}

auto actionSdac(const MonitorFields& f, const board::Context& ctx, const Values& v, rp::cli::Output& out) -> int {
    std::vector<double> volts;
    if (v.isExplicit("voltage")) {
        volts = v.getAll<double>("voltage");
    }
    const size_t outputs = board::slowDacChannels(ctx).size();
    if (volts.empty() || volts.size() > outputs) {
        Json d = Json::object();
        d["given"] = static_cast<uint64_t>(volts.size());
        d["outputs"] = static_cast<uint64_t>(outputs);
        fail(Exit::Param, "Give 1 to " + std::to_string(outputs) + " voltages (AOUT0 first)", d, "For example: monitor --sdac 0.5 1.2");
    }
    for (size_t i = 0; i < volts.size(); ++i) {
        if (const auto range = board::slowDacRange(ctx, static_cast<int>(i))) {
            rp::cli::requireInRange("voltage", volts[i], *range, "of AOUT" + std::to_string(i));
        }
    }
    if (!out.isJson()) {
        std::vector<std::string> args = {"-sdac"};
        for (const double x : volts) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.9g", x);
            args.emplace_back(buf);
        }
        return runLegacy(args);
    }
    initApi(out);
    for (size_t i = 0; i < volts.size(); ++i) {
        const int code = rp_AOpinSetValue(static_cast<unsigned>(i), static_cast<float>(volts[i]));
        if (code != RP_OK) {
            throw rp::cli::CliError(rp::cli::fromRp(code, "rp_AOpinSetValue(AOUT" + std::to_string(i) + ")"));
        }
        out.set(f.sdacName, {i}, "AOUT" + std::to_string(i));
        out.set(f.sdacValueV, {i}, volts[i]);
    }
    return 0;
}

auto actionClock(const MonitorFields& f, rp::cli::Output& out) -> int {
    initApi(out);
    uint32_t hz = 0;
    RP_CLI_TRY(rp_GetFreqCounter(&hz));
    out.set(f.clockHz, static_cast<uint64_t>(hz));
    return 0;
}

auto actionReserved(const MonitorFields& f, rp::cli::Output& out) -> int {
    initApi(out);
    uint32_t start = 0;
    uint32_t size = 0;
    RP_CLI_TRY(rp_AcqAxiGetMemoryRegion(&start, &size));
    out.set(f.reservedStart, static_cast<uint64_t>(start));
    out.set(f.reservedEnd, static_cast<uint64_t>(start) + size);
    out.set(f.reservedSize, static_cast<uint64_t>(size));
    return 0;
}

auto actionIdentity(const MonitorFields& f, const std::string& action, rp::cli::Output& out) -> int {
    if (action == "fpga") {
        const char* s = nullptr;
        RP_CLI_TRY_HP(rp_HPGetFPGAVersion(&s));
        out.set(f.fpga, s != nullptr ? s : "");
    } else if (action == "dts") {
        const char* s = nullptr;
        RP_CLI_TRY_HP(rp_HPGetDTSVersion(&s));
        out.set(f.dts, s != nullptr ? s : "");
    } else if (action == "name") {
        char* s = nullptr;
        RP_CLI_TRY_HP(rp_HPGetModelName(&s));
        out.set(f.modelName, s != nullptr ? s : "");
    } else {
        rp_HPeModels_t model{};
        RP_CLI_TRY_HP(rp_HPGetModel(&model));
        out.set(f.modelId, static_cast<int64_t>(model));
    }
    return 0;
}

auto optionalString(const std::optional<std::string>& s) -> Json {
    return s ? Json(*s) : Json();
}

auto actionVersions(const MonitorFields& f, const board::Context& ctx, rp::cli::Output& out) -> int {
    const board::Versions v = board::versions();
    const Json model = ctx.available() ? Json(ctx.facts().modelName) : Json();
    const Json modelId = ctx.available() ? Json(static_cast<int64_t>(ctx.facts().modelId)) : Json();
    if (out.isJson()) {
        out.set(f.verTool, v.tool);
        out.set(f.verEcosystem, optionalString(v.ecosystem));
        out.set(f.verEcosystemBuild, optionalString(v.ecosystemBuild));
        out.set(f.verOs, optionalString(v.os));
        out.set(f.verFpga, optionalString(v.fpga));
        out.set(f.verDts, optionalString(v.dts));
        out.set(f.verModelName, model);
        out.set(f.verModelId, modelId);
        return 0;
    }
    const auto line = [&](const char* key, const std::optional<std::string>& value) {
        std::fprintf(out.text(), "%-16s%s\n", key, value ? value->c_str() : "-");
    };
    line("tool:", v.tool);
    line("ecosystem:", v.ecosystem);
    line("ecosystem build:", v.ecosystemBuild);
    line("os:", v.os);
    line("fpga:", v.fpga);
    line("dts:", v.dts);
    line("model name:", ctx.available() ? std::optional<std::string>(ctx.facts().modelName) : std::nullopt);
    line("model id:", ctx.available() ? std::optional<std::string>(std::to_string(ctx.facts().modelId)) : std::nullopt);
    return 0;
}

auto actionRead(const MonitorFields& f, const Values& v, rp::cli::Output& out) -> int {
    const auto address = v.get<uint32_t>("address");
    const bool counted = v.isExplicit("count");
    const uint32_t count = counted ? v.get<uint32_t>("count") : 1;
    checkWindow(address, count);
    std::vector<uint32_t> words(count);
    {
        Window w(address);
        for (uint32_t i = 0; i < count; ++i) {
            words[i] = *w.word(address + 4 * i);
        }
    }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t a = address + 4 * i;
        if (out.isJson()) {
            out.set(f.readAddress, {i}, static_cast<uint64_t>(a));
            out.set(f.readValue, {i}, static_cast<uint64_t>(words[i]));
        } else if (counted) {
            std::fprintf(out.text(), "0x%08x 0x%08x\n", a, words[i]);  // "monitor ADDR-COUNT"
        } else {
            std::fprintf(out.text(), "0x%08x\n", words[i]);  // "monitor ADDR"
        }
    }
    return 0;
}

auto actionWrite(const MonitorFields& f, const Values& v, rp::cli::Output& out) -> int {
    const auto address = v.get<uint32_t>("address");
    const auto value = v.get<uint32_t>("value");
    checkWindow(address, 1);
    {
        Window w(address);
        *w.word(address) = value;
    }
    out.set(f.writeAddress, static_cast<uint64_t>(address));
    out.set(f.writeValue, static_cast<uint64_t>(value));
    return 0;  // nothing in the text mode, as "monitor ADDR VALUE"
}

// The old forms of the actions that the text mode runs through the old code.
auto legacyForm(const std::string& action) -> std::string {
    static const std::vector<std::pair<std::string, std::string>> forms = {
        {"ams", "-ams"},           {"ams_graph", "-ams_graph"},       {"clock", "-c"},
        {"fpga", "-f"},            {"dts", "-d"},                     {"name", "-n"},
        {"id", "-i"},              {"print_house", "-ph"},            {"print_osc", "-posc"},
        {"print_asg", "-pasg"},    {"print_asg_ch1", "-pasg_ch1"},    {"print_asg_ch2", "-pasg_ch2"},
        {"print_ams", "-pams"},    {"print_daisy", "-pdaisy"},        {"reserved", "-r"},
    };
    for (const auto& [name, form] : forms) {
        if (name == action) {
            return form;
        }
    }
    return {};
}

}  // namespace

auto setLeaseRoot(const std::string& root) -> void {
    g_leaseRoot = root;
}

auto run(const Monitor& m, const board::Context& ctx, const Values& v, rp::cli::Output& out) -> int {
    const MonitorFields& f = m.fields;
    const std::string& action = v.action();
    if (!out.isJson() && v.actionForm().empty()) {
        // no action (--quiet, --verbose alone): the help, as the old monitor without arguments: stderr, 1
        std::fputs(rp::cli::renderHelp(m.spec).c_str(), stderr);
        return 1;
    }
    if (action == "read") {
        return actionRead(f, v, out);
    }
    if (action == "write" || action == "sdac") {
        checkLease();
    }
    if (action == "write") {
        return actionWrite(f, v, out);
    }
    if (action == "sdac") {
        return actionSdac(f, ctx, v, out);
    }
    if (action == "versions") {
        return actionVersions(f, ctx, out);
    }
    if (!out.isJson()) {
        const std::string form = legacyForm(action);
        if (form.empty()) {
            fail(Exit::Internal, "Unhandled action '" + action + "'");
        }
        return runLegacy({form});
    }
    if (std::find(textOnlyActions().begin(), textOnlyActions().end(), action) != textOnlyActions().end()) {
        fail(Exit::Param, "'" + v.actionForm() + "' has no JSON form", detailsOf("action", Json(v.actionForm())),
             "Run it without --json: its output is the text of librp or a live screen.");
    }
    if (action == "ams") {
        return actionAms(f, out);
    }
    if (action == "clock") {
        return actionClock(f, out);
    }
    if (action == "reserved") {
        return actionReserved(f, out);
    }
    if (action == "fpga" || action == "dts" || action == "name" || action == "id") {
        return actionIdentity(f, action, out);
    }
    fail(Exit::Internal, "Unhandled action '" + action + "'");
}

}  // namespace monitor
