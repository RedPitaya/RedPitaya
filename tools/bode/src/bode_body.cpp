/**
 * @brief The named form of bode: the sweep of the old tool (the same librpapp calls, the same
 * frequencies, the same averaging) with the checks, the locks, the cleanup and the JSON result of
 * rp-cli.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "bode_body.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "rp-cli/fpga.h"
#include "rp-cli/locks.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/wait.h"

namespace bodetool {

namespace board = rp::cli::board;
namespace files = rp::cli::files;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;

namespace {

auto detail(const char* option, Json value = Json()) -> Json {
    Json d = Json::object();
    d["option"] = option;
    if (!value.isNull()) {
        d["value"] = value;
    }
    return d;
}

// The lock of a subsystem until the end of the cleanup of run() (after librp is released).
auto holdLock(const char* subsystem, rp::cli::Output& out, const std::string& root) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take(subsystem, "bode", root));
    out.onCleanup(std::string("release the ") + subsystem + " lock", [lock]() mutable { lock.reset(); });
}

struct Point {
    float freq = 0;
    float gainDb = 0;   // raw: averaged over the measurements that gave a number
    float phaseDeg = 0;  // raw: of the last measurement that gave a number
    float shownGain = 0;   // corrected unless --calibrate
    float shownPhase = 0;
};

}  // namespace

auto run(const Bode& b, const board::Context& ctx, const Values& v, rp::cli::Output& out, BodeHw& hw) -> int {
    if (!ctx.available()) {
        fail(Exit::Hw, ctx.problem() ? ctx.problem()->message : "The board model could not be read");
    }
    board::requireFeature(ctx, board::Feature::Dac);
    if (ctx.facts().adcChannels < 2) {
        fail(Exit::Unsupported, "bode needs two inputs (IN1 and IN2); " + ctx.facts().modelName + " has " + std::to_string(ctx.facts().adcChannels));
    }

    // --- the sweep, checked before the board is touched
    const double start = v.get<double>("start_freq");
    const double stop = v.get<double>("stop_freq");
    if (stop < start) {
        fail(Exit::Range, "--stop-freq " + rp::cli::formatSi(stop, "Hz") + " is below --start-freq " + rp::cli::formatSi(start, "Hz"), detail("stop_freq", stop),
             "Give the lower frequency with --start-freq.");
    }
    if (start <= 0) {
        fail(Exit::Range, "--start-freq must be above 0 Hz", detail("start_freq", start));
    }
    const auto steps = v.get<unsigned>("steps");
    const bool log = v.get<std::string>("scale") == "log";
    const auto averaging = v.get<unsigned>("averaging");
    const double amplitude = v.get<double>("amplitude");
    const double offset = v.get<double>("offset");
    if (amplitude <= 0) {
        fail(Exit::Range, "--amplitude must be above 0 V", detail("amplitude", amplitude));
    }
    board::requireAmplitudeAndOffset(ctx, 1, amplitude, offset);
    const auto probe = v.get<unsigned>("probe");
    const bool calibrate = v.has("calibrate");
    const bool useCalibration = !calibrate && v.get<bool>("calibration");
    const auto freqs = sweepFrequencies(start, stop, steps, log);

    const auto target = files::outputTarget(v, b.out);
    std::unique_ptr<files::Sink> sink;
    if (target) {
        sink = files::Sink::open(*target, 64 + static_cast<uint64_t>(steps) * 48);
    }

    // --- the board: the image, both locks, librp
    board::requireFpga("v0.94", "bode", &out, hw.root());
    holdLock("fast_dac", out, hw.root());
    holdLock("fast_adc", out, hw.root());

    std::string calibration = "off";
    if (calibrate) {
        calibration = "written";  // the raw response; the file is replaced at the end
    } else if (useCalibration) {
        calibration = hw.readCalibration() ? "used" : "missing";
    }

    const int code = hw.init();
    out.onCleanup("release librp", [&hw] { hw.release(); });
    RP_CLI_TRY(code);
    out.onCleanup("turn output 1 off", [&hw] { hw.outputOff(); });

    // --- the sweep
    std::FILE* t = out.isJson() ? nullptr : out.text();
    if (t != nullptr) {
        std::fprintf(t, "Frequency [Hz]         Amplitude [dB]        Phase [deg]\n");
        std::fflush(t);
    }
    std::vector<Point> points;
    uint64_t skipped = 0;
    for (const float f : freqs) {
        float sum = 0;
        unsigned valid = 0;
        float phase = 0;
        for (unsigned i = 0; i < averaging; ++i) {
            rp::cli::checkInterrupted();
            float g = 0;
            float p = 0;
            if (hw.measure(static_cast<float>(amplitude), static_cast<float>(offset), kPeriods, f, static_cast<float>(probe), &g, &p)) {
                sum += g;
                phase = p;
                ++valid;
            }
        }
        if (valid == 0) {
            ++skipped;
            Json d = Json::object();
            d["frequency_hz"] = static_cast<double>(f);
            out.warn("No measurement at " + rp::cli::formatSi(f, "Hz") + " gave a number (no signal on an input?): the point is left out", d);
            continue;
        }
        Point pt;
        pt.freq = f;
        pt.gainDb = sum / static_cast<float>(valid);
        pt.phaseDeg = phase;
        pt.shownGain = calibrate ? pt.gainDb : hw.calibGain(f, pt.gainDb);
        pt.shownPhase = calibrate ? pt.phaseDeg : hw.calibPhase(f, pt.phaseDeg);
        points.push_back(pt);
        if (t != nullptr) {
            std::fprintf(t, "%.2f    %.10f    %.10f\n", pt.freq, pt.shownGain, pt.shownPhase);
            std::fflush(t);
        } else {
            out.debug(rp::cli::formatSi(f, "Hz") + ": " + std::to_string(pt.shownGain) + " dB, " + std::to_string(pt.shownPhase) + " deg");
        }
    }
    hw.outputOff();

    // --- the calibration: replaced only after a whole sweep
    if (calibrate) {
        if (points.empty()) {
            fail(Exit::Hw, "No point of the calibration sweep gave a number: /tmp/ba_calib.data is left as it was", Json::object(),
                 "Connect OUT1 to IN1 and IN2.");
        }
        hw.resetCalibration();
        for (const auto& p : points) {
            if (hw.writeCalibration(p.freq, p.gainDb, p.phaseDeg) != 0) {
                fail(Exit::Io, "Cannot write /tmp/ba_calib.data");
            }
        }
    }

    // --- the table to a file
    files::FileList list(out, b.out);
    if (sink) {
        files::CsvWriter w(*sink, {{"frequency", "Hz"}, {"gain", "dB"}, {"phase", "deg"}});
        for (const auto& p : points) {
            w.row({static_cast<double>(p.freq), static_cast<double>(p.shownGain), static_cast<double>(p.shownPhase)});
        }
        w.flush();
        list.add(sink->commit());
    }

    // --- the result
    const auto num = [](float x) { return std::isfinite(x) ? Json(static_cast<double>(x)) : Json(); };
    out.set(b.channel, uint64_t(1));
    out.set(b.amplitudeV, amplitude);
    out.set(b.offsetV, offset);
    out.set(b.startHz, start);
    out.set(b.stopHz, stop);
    out.set(b.steps, static_cast<uint64_t>(steps));
    out.set(b.scale, log ? "log" : "lin");
    out.set(b.averaging, static_cast<uint64_t>(averaging));
    out.set(b.probe, static_cast<uint64_t>(probe));
    out.set(b.periods, static_cast<uint64_t>(kPeriods));
    out.set(b.calibration, calibration);
    out.set(b.skipped, skipped);
    out.result()["points"] = Json::array();
    for (size_t i = 0; i < points.size(); ++i) {
        out.set(b.frequencyHz, {i}, static_cast<double>(points[i].freq));
        out.set(b.gainDb, {i}, num(points[i].shownGain));
        out.set(b.phaseDeg, {i}, num(points[i].shownPhase));
    }
    return 0;
}

}  // namespace bodetool
