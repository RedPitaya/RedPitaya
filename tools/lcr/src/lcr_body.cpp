/**
 * @brief The named form of lcr: one measurement as the old tool makes it (the same librpapp_lcr
 * calls and waits) with the checks, the locks, the cleanup and the JSON result of rp-cli.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "lcr_body.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

#include "rp-cli/fpga.h"
#include "rp-cli/locks.h"
#include "rp-cli/wait.h"

namespace lcrtool {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;

namespace {

auto holdLock(const char* subsystem, rp::cli::Output& out, const std::string& root) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take(subsystem, "lcr", root));
    out.onCleanup(std::string("release the ") + subsystem + " lock", [lock]() mutable { lock.reset(); });
}

// A wait that a signal ends (E_INTERRUPTED).
auto pause(std::chrono::milliseconds d) -> void {
    const auto end = std::chrono::steady_clock::now() + d;
    while (std::chrono::steady_clock::now() < end) {
        rp::cli::checkInterrupted();
        std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(std::chrono::milliseconds(10), end - std::chrono::steady_clock::now()));
    }
    rp::cli::checkInterrupted();
}

auto codeDetails(const char* call, int code) -> Json {
    Json d = Json::object();
    d["call"] = call;
    d["code"] = code;
    return d;
}

}  // namespace

auto run(const Lcr& l, const board::Context& ctx, const Values& v, rp::cli::Output& out, LcrHw& hw, std::chrono::milliseconds settle) -> int {
    if (!ctx.available()) {
        fail(Exit::Hw, ctx.problem() ? ctx.problem()->message : "The board model could not be read");
    }
    std::string why;
    if (!modelSupported(ctx, &why)) {
        fail(Exit::Unsupported, "lcr does not work here: " + why);
    }
    const bool onlyShunt = v.has("set_shunt");
    if (!onlyShunt && !v.has("freq")) {
        fail(Exit::Param, "Give --freq (a measurement) or --set-shunt (only the shunt relay)");
    }
    const auto freq = onlyShunt ? 0u : v.get<unsigned>("freq");
    const std::string shuntName = v.get<std::string>(onlyShunt ? "set_shunt" : "shunt");
    const int shunt = shuntIndex(shuntName);
    const bool autoShunt = shunt < 0;
    const auto deadline = rp::cli::Deadline::after(v.get<rp::cli::Duration>("timeout"));

    // --- the board: the image, both locks, the module
    board::requireFpga("v0.94", "lcr", &out, hw.root());
    holdLock("fast_dac", out, hw.root());
    holdLock("fast_adc", out, hw.root());
    if (!hw.moduleConnected()) {
        fail(Exit::Hw, "The LCR extension module is not connected (no answer of its I2C expander at 0x20 on /dev/i2c-0)", Json::object(),
             "Plug the LCR extension module into the extension connector of the board.");
    }
    if (onlyShunt) {
        // the old lcr -s N: lcrApp_LcrSetShunt only (I2C), no librp, no generator
        if (const int c = hw.setShunt(shunt); c != 0) {
            fail(Exit::Hw, "Cannot select the shunt " + shuntName + " on the module (" + std::to_string(c) + ")", codeDetails("lcrApp_LcrSetShunt", c));
        }
        out.set(l.shuntOhm, shuntOhm(shunt));
        out.set(l.shuntAuto, false);
        for (const auto* f : {&l.frequencyHz, &l.correction, &l.zOhm, &l.phaseDeg, &l.lsH, &l.csF, &l.rsOhm, &l.lpH, &l.cpF, &l.rpOhm, &l.q, &l.d,
                              &l.xsOhm, &l.gpS, &l.bpS, &l.yAbsS, &l.phaseYDeg}) {
            out.set(*f, Json());
        }
        if (!out.isJson()) {
            std::fprintf(out.text(), "Shunt      %s\n", rp::cli::formatSi(shuntOhm(shunt), "Ohm").c_str());
        }
        return 0;
    }
    const auto calib = std::filesystem::path(hw.root()) / "opt/redpitaya/www/apps/lcr_meter";
    std::error_code ec;
    const bool correction = std::filesystem::exists(calib / "CALIB_OPEN", ec) && std::filesystem::exists(calib / "CALIB_SHORT", ec);

    const int code = hw.init();
    out.onCleanup("stop the LCR meter, outputs off, release librp", [&hw] { hw.release(); });
    if (code != 0) {
        fail(Exit::Hw, "The LCR meter could not start (lcrApp_lcrInit: " + std::to_string(code) + ")", codeDetails("lcrApp_lcrInit", code));
    }
    if (ctx.facts().adcAcDc) {
        hw.setDcCoupling();
    }
    if (const int c = hw.setShunt(shunt); c != 0) {
        fail(Exit::Hw, "Cannot select the shunt " + shuntName + " on the module (" + std::to_string(c) + ")", codeDetails("lcrApp_LcrSetShunt", c));
    }
    if (const int c = hw.start(freq); c != 0) {
        fail(Exit::Hw, "The generator or the measurement did not start (" + std::to_string(c) + ")", codeDetails("lcrApp_LcrRun", c));
    }

    // --- the waits of the old tool: auto until the shunt stays the same for one wait, fixed one wait
    if (autoShunt) {
        int previous = -1;
        int current = hw.shunt();
        while (previous != current) {
            if (deadline.expired()) {
                Json d = Json::object();
                d["waiting_for"] = "the automatic ranging";
                d["shunt_ohm"] = shuntOhm(current);
                fail(Exit::Timeout, "The automatic ranging did not settle within the timeout", d, "Give a fixed --shunt or a longer --timeout.");
            }
            pause(settle);
            previous = current;
            current = hw.shunt();
        }
    } else {
        pause(settle);
    }
    const int used = hw.shunt();
    LcrData m;
    if (const int c = hw.read(&m); c != 0) {
        fail(Exit::Hw, "No measurement of the LCR meter (" + std::to_string(c) + ")", codeDetails("lcrApp_LcrCopyParams", c));
    }

    const auto num = [](double x) { return std::isfinite(x) ? Json(x) : Json(); };
    out.set(l.frequencyHz, static_cast<uint64_t>(freq));
    out.set(l.shuntOhm, shuntOhm(used));
    out.set(l.shuntAuto, autoShunt);
    out.set(l.correction, correction);
    out.set(l.zOhm, num(m.z));
    out.set(l.phaseDeg, num(m.phase));
    out.set(l.lsH, num(m.ls));
    out.set(l.csF, num(m.cs));
    out.set(l.rsOhm, num(m.rs));
    out.set(l.lpH, num(m.lp));
    out.set(l.cpF, num(m.cp));
    out.set(l.rpOhm, num(m.rp));
    out.set(l.q, num(m.q));
    out.set(l.d, num(m.d));
    out.set(l.xsOhm, num(m.xs));
    out.set(l.gpS, num(m.gp));
    out.set(l.bpS, num(m.bp));
    out.set(l.yAbsS, num(m.yAbs));
    out.set(l.phaseYDeg, num(m.phaseY));

    if (!out.isJson()) {
        std::FILE* t = out.text();
        const auto si = [](double x, const char* unit) { return rp::cli::formatSi(x, unit); };
        std::fprintf(t, "Frequency  %s, shunt %s%s\n", si(freq, "Hz").c_str(), si(shuntOhm(used), "Ohm").c_str(), autoShunt ? " (auto)" : "");
        std::fprintf(t, "|Z|        %s\nPhase      %.3f deg\n", si(m.z, "Ohm").c_str(), m.phase);
        std::fprintf(t, "Ls         %s\nCs         %s\nRs         %s\n", si(m.ls, "H").c_str(), si(m.cs, "F").c_str(), si(m.rs, "Ohm").c_str());
        std::fprintf(t, "Lp         %s\nCp         %s\nRp         %s\n", si(m.lp, "H").c_str(), si(m.cp, "F").c_str(), si(m.rp, "Ohm").c_str());
        std::fprintf(t, "Q          %.6g\nD          %.6g\nXs         %s\n", m.q, m.d, si(m.xs, "Ohm").c_str());
        std::fprintf(t, "Gp         %s\nBp         %s\n|Y|        %s\nPhase Y    %.3f deg\n", si(m.gp, "S").c_str(), si(m.bp, "S").c_str(), si(m.yAbs, "S").c_str(), m.phaseY);
    }
    return 0;
}

}  // namespace lcrtool
