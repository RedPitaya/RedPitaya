/**
 * @brief The body of rp-la.
 *
 * A capture: every check first (options, decoders, files), then the FPGA image (--load-fpga), the
 * "la" lock, librp-la. librp-la waits for the end of a capture without a timeout, so the wait runs
 * in a thread and the tool waits for it with its own deadline; a capture that has to end early
 * (timeout, signal) is ended by a software trigger, then the FPGA still writes the post-trigger
 * samples (post / rate).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "la_body.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <new>
#include <thread>

#include "rle.h"
#include "rp-cli/error.h"
#include "rp-cli/files.h"
#include "rp-cli/locks.h"
#include "rp-cli/units.h"
#include "rp-cli/wait.h"

namespace latool {

namespace {

using rp::cli::Duration;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Output;
using rp::cli::Values;
namespace board = rp::cli::board;
namespace files = rp::cli::files;

constexpr const char* kImage = "logic";
constexpr const char* kTool = "rp-la";

auto detail(const char* option, Json value = Json()) -> Json {
    Json d = Json::object();
    d["option"] = option;
    if (!value.isNull()) {
        d["value"] = std::move(value);
    }
    return d;
}

auto number(double v) -> std::string {
    char b[40];
    std::snprintf(b, sizeof(b), "%.9g", v);
    return b;
}

struct Plan {
    double baseHz = 0;
    uint32_t dec = 1;
    double rate = 0;
    uint64_t pre = 0;
    uint64_t post = 0;
    std::array<Edge, kLines> trig{};
    std::string trigText = "now";
    bool now = true;
    std::string mode = "basic";
    std::vector<DecoderSpec> decoders;
    Duration timeout;
};

auto baseRate(const board::Context& ctx) -> double {
    const auto& f = ctx.facts();  // E_HW without a profile
    if (f.baseRateHz == 0) {
        fail(Exit::Hw, "The board profile gives no FPGA clock (rp_HPGetBaseSpeedHz)");
    }
    return f.baseRateHz;
}

// The rate: --decimation, or --rate snapped to the nearest whole decimation.
auto rateOf(const Values& v, double base, Output& out, uint32_t& dec) -> double {
    if (v.has("rate")) {
        const double want = v.get<double>("rate");
        const double d = std::clamp(std::round(base / want), 1.0, double(kMaxDecimation));
        dec = static_cast<uint32_t>(d);
        const double got = base / dec;
        if (std::fabs(got - want) > want * 1e-6) {
            Json x = detail("rate", want);
            x["rate_hz"] = got;
            x["decimation"] = dec;
            out.warn("--rate " + number(want) + " Hz is not the FPGA clock / a whole decimation 1.." + std::to_string(kMaxDecimation) + ": " + number(got) + " Hz (decimation " +
                         std::to_string(dec) + ")",
                     x);
        }
        return got;
    }
    dec = static_cast<uint32_t>(v.get<uint64_t>("decimation"));
    return base / dec;
}

auto samplesOption(const Values& v, const char* count, const char* time, double rate) -> uint64_t {
    if (v.has(time)) {
        const double s = v.get<Duration>(time).seconds();
        const double n = std::llround(s * rate);
        if (n > double(kMaxSide)) {
            fail(Exit::Range, std::string("--") + time + " " + number(s) + " s is " + number(n) + " samples at " + number(rate) + " Hz, more than " + std::to_string(kMaxSide),
                 detail(time, s), "a lower rate or a shorter time");
        }
        return static_cast<uint64_t>(n);
    }
    return v.get<uint64_t>(count);
}

auto edgeOf(const std::string& line, const std::string& value) -> Edge {
    if (value == "rising") return Edge::Rising;
    if (value == "falling") return Edge::Falling;
    if (value == "both") return Edge::Both;
    if (value == "high") return Edge::High;
    if (value == "low") return Edge::Low;
    fail(Exit::Param, "--trigger " + line + "=" + value + ": not rising, falling, both, high or low", detail("trigger", line + "=" + value), "e.g. --trigger DIN0=rising");
}

auto planOf(const Values& v, const board::Context& ctx, Output& out) -> Plan {
    Plan p;
    p.baseHz = baseRate(ctx);
    p.rate = rateOf(v, p.baseHz, out, p.dec);
    p.pre = samplesOption(v, "pre", "pre_time", p.rate);
    p.post = samplesOption(v, "post", "post_time", p.rate);
    if (p.post == 0) {
        fail(Exit::Range, "--post-time gives 0 samples at " + number(p.rate) + " Hz", detail("post_time"), "a longer time or a higher rate");
    }
    p.trig.fill(Edge::None);
    std::string edgeLine;
    std::string text;
    for (const auto& kv : v.getAll<rp::cli::KeyValue>("trigger")) {
        const auto line = lineIndex(kv.key);
        if (!line) {
            fail(Exit::Param, "--trigger " + kv.key + ": not a line", detail("trigger", kv.key), "DIN0..DIN7");
        }
        if (p.trig[*line] != Edge::None) {
            fail(Exit::Param, "--trigger " + lineName(*line) + " is given twice", detail("trigger", kv.key), "one condition per line");
        }
        const Edge e = edgeOf(kv.key, kv.value);
        if (e == Edge::Rising || e == Edge::Falling || e == Edge::Both) {
            if (!edgeLine.empty()) {
                fail(Exit::Param, "Only one line can trigger on an edge: " + edgeLine + " and " + lineName(*line), detail("trigger", kv.key + "=" + kv.value),
                     "keep one edge, use high or low on the other lines");
            }
            edgeLine = lineName(*line);
        }
        p.trig[*line] = e;
        text += (text.empty() ? "" : ",") + lineName(*line) + "=" + kv.value;
    }
    p.now = text.empty();
    p.trigText = p.now ? "now" : text;
    p.mode = v.get<std::string>("mode");
    for (const auto& d : v.getAll<std::string>("decode")) {
        p.decoders.push_back(parseDecoder(d, p.rate));
    }
    p.timeout = v.get<Duration>("timeout");
    return p;
}

// --decoded-out: a CSV file, checked and opened before the capture.
auto decodedSink(const Values& v) -> std::unique_ptr<files::Sink> {
    if (!v.has("decoded_out")) {
        return nullptr;
    }
    files::Target t;
    t.kind = files::Target::Kind::File;
    t.path = v.get<std::string>("decoded_out");
    t.format = files::Format::Csv;
    t.force = v.has("force");
    t.sha256 = v.has("sha256");
    if (t.path.empty() || t.path.rfind("tcp://", 0) == 0) {
        fail(Exit::Param, "--decoded-out takes a file name", detail("decoded_out", t.path), "e.g. --decoded-out /root/uart.csv");
    }
    return files::Sink::open(t, 0);
}

auto csvText(const std::string& s) -> std::string {
    if (s.find_first_of(",\"\n") == std::string::npos) {
        return s;
    }
    std::string q = "\"";
    for (const char c : s) {
        q += c == '"' ? std::string("\"\"") : std::string(1, c);
    }
    return q + "\"";
}

// Runs the decoders on the words: decoders[] of the result, every item into `sink` (CSV).
auto decodeAll(const std::vector<DecoderSpec>& decoders, const uint8_t* words, size_t bytes, double rate, double triggerSample, LaHw& hw, Output& out,
               const DecoderFields& f, files::Sink* sink) -> std::vector<std::pair<std::string, size_t>> {
    std::vector<std::pair<std::string, size_t>> counts;
    if (sink != nullptr) {
        const std::string head = "decoder,line,time_s,duration_s,annotation,value,bits,error\n";
        sink->write(head.data(), head.size());
    }
    for (size_t i = 0; i < decoders.size(); ++i) {
        const auto& d = decoders[i];
        rp::cli::checkInterrupted();
        out.set(f.name, {i}, d.name);
        out.set(f.settings, {i}, d.text);
        const auto packets = hw.decode(d, words, bytes);
        size_t errors = 0;
        size_t shown = 0;
        std::string buf;
        for (const auto& p : packets) {
            const bool error = d.errorAnnotations.count(p.control) != 0;
            errors += error ? 1 : 0;
            const double t = (p.startSample - triggerSample) / rate;
            const double len = p.lengthSamples / rate;
            const std::string what = hw.annotation(d.type, p.control);
            if (shown < kFirstPackets) {
                out.set(f.pTimeS, {i, shown}, t);
                out.set(f.pDurationS, {i, shown}, len);
                out.set(f.pLine, {i, shown}, p.line);
                out.set(f.pAnnotation, {i, shown}, what);
                out.set(f.pValue, {i, shown}, uint64_t(p.data));
                out.set(f.pBits, {i, shown}, double(p.bits));
                out.set(f.pError, {i, shown}, error);
                ++shown;
            }
            if (sink != nullptr) {
                buf += d.name + "," + csvText(p.line) + "," + number(t) + "," + number(len) + "," + csvText(what) + "," + std::to_string(p.data) + "," + number(p.bits) + "," +
                       (error ? "1" : "0") + "\n";
                if (buf.size() > (1u << 16)) {
                    sink->write(buf.data(), buf.size());
                    buf.clear();
                }
            }
        }
        if (sink != nullptr && !buf.empty()) {
            sink->write(buf.data(), buf.size());
        }
        out.set(f.packets, {i}, uint64_t(packets.size()));
        out.set(f.errors, {i}, uint64_t(errors));
        if (shown == 0) {
            out.result()["decoders"].element(i)["first"] = Json::array();
        }
        counts.emplace_back(d.name, packets.size());
    }
    if (decoders.empty()) {
        out.result()["decoders"] = Json::array();
    }
    return counts;
}

// The capture runs out in librp-la's wait; this ends it early and joins.
struct Waiter {
    std::thread thread;
    std::atomic<bool> done{false};
    std::atomic<int> rc{0};
    bool joined = false;
};

auto finishCapture(LaHw& hw, Waiter& w, double postSeconds) -> void {
    if (w.joined || !w.thread.joinable()) {
        return;
    }
    // a software trigger ends the wait for the trigger; the FPGA then writes the post-trigger samples.
    // Fired again if the capture does not end (the FPGA takes it only once the pre-trigger samples are in).
    const auto again = std::chrono::milliseconds(500) + std::chrono::milliseconds(static_cast<int64_t>(postSeconds * 1000));
    while (!w.done) {
        hw.softwareTrigger();
        const auto until = std::chrono::steady_clock::now() + again;
        while (!w.done && std::chrono::steady_clock::now() < until) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    w.thread.join();
    w.joined = true;
}

auto holdLaLock(Output& out, const Env& env) -> void {
    auto lock = std::make_shared<board::SubsystemLock>(board::SubsystemLock::take("la", kTool, env.root));
    out.onCleanup("release the la lock", [lock]() mutable { lock.reset(); });
}

auto printLines(std::FILE* f, const CaptureSummary& s, double rate, uint64_t trig) -> void {
    std::fprintf(f, "%-5s %-7s %5s %5s %9s %9s %12s %7s\n", "line", "pin", "first", "last", "rising", "falling", "frequency", "high");
    for (int l = 0; l < kLines; ++l) {
        const auto& x = s.lines[l];
        const auto period = x.periodSamples();
        const std::string fr = period ? number(rate / *period) + " Hz" : "-";
        std::fprintf(f, "%-5s %-7s %5d %5d %9llu %9llu %12s %6.1f%%\n", lineName(l).c_str(), pinName(l).c_str(), x.first, x.last, (unsigned long long)x.rising,
                     (unsigned long long)x.falling, fr.c_str(), s.samples ? 100.0 * double(x.highSamples) / double(s.samples) : 0.0);
    }
    (void)trig;
}

auto capture(const La& la, const board::Context& ctx, const Values& v, Output& out, LaHw& hw, const Env& env) -> int {
    if (v.has("in")) {
        fail(Exit::Param, "--in goes with --decode-file", detail("in"), "rp-la --decode-file --in FILE --rate HZ --decode ...");
    }
    const Plan p = planOf(v, ctx, out);
    // the files before the board: a wrong path must not cost a capture
    files::FileList list(out, la.out);
    const auto target = files::outputTarget(v, la.out);
    auto sink = target ? files::Sink::open(*target, 0) : nullptr;
    auto decSink = decodedSink(v);
    if (decSink && p.decoders.empty()) {
        fail(Exit::Param, "--decoded-out without --decode", detail("decoded_out"), "add --decode TYPE:...");
    }

    std::optional<std::string> replaced;
    if (v.has("load_fpga")) {
        board::loadFpga(kImage, kTool, &replaced, env.root, env.runCommand);
        if (replaced) {
            out.info("Loaded the FPGA image 'logic' (it replaced '" + *replaced + "'); rp-la --restore-fpga loads v0.94 again");
        }
    }
    const auto st = board::requireFpga(kImage, kTool, &out, env.root);
    holdLaLock(out, env);

    if (hw.open() != 0) {
        fail(Exit::Hw, "Can not open the logic analyzer (/dev/uio/la@40300000, /dev/uio/la_dma@80420000, /dev/rp_resmem)", Json::object(),
             "librp-la and the devicetree of the image 'logic' must be of the same build (the DMA through rp_resmem)");
    }
    out.onCleanup("close the logic analyzer", [&hw] { hw.close(); });
    // the open resets RLE, decimation and triggers: everything after it
    if (hw.enableRle(true) != 0 || hw.setPolarity(p.mode == "pro" ? 0xffff : 0) != 0 || hw.setTriggers(p.trig) != 0) {
        fail(Exit::Hw, "librp-la refused the settings of the capture");
    }
    const uint64_t worst = 2 * (p.pre + p.post);
    const uint64_t ring = hw.ringBytes();
    if (ring != 0 && worst > ring) {
        Json d = Json::object();
        d["needed_bytes"] = worst;
        d["ring_bytes"] = ring;
        out.warn("A signal that changes at every sample needs " + std::to_string(worst) + " bytes, the DMA ring has " + std::to_string(ring) +
                     ": then the oldest samples are lost (the RLE words of a quiet signal hold up to 256 samples)",
                 d);
    }

    const auto started = std::chrono::steady_clock::now();
    if (hw.run(static_cast<uint32_t>(p.pre), static_cast<uint32_t>(p.post), p.dec) != 0) {
        fail(Exit::Hw, "librp-la did not start the capture (rp_Run)");
    }
    auto waiter = std::make_shared<Waiter>();
    LaHw* hwp = &hw;
    waiter->thread = std::thread([hwp, waiter] {
        waiter->rc = hwp->waitData();
        waiter->done = true;
    });
    const double postSeconds = double(p.post) / p.rate;
    out.onCleanup("end the capture", [hwp, waiter, postSeconds] { finishCapture(*hwp, *waiter, postSeconds); });

    const auto nanos = [](double s) { return std::chrono::nanoseconds(static_cast<int64_t>(s * 1e9)); };
    const auto isDone = [&] { return waiter->done.load(); };
    if (p.now) {
        // the FPGA takes the trigger only once the pre-trigger samples are in: wait for them, fire, wait for
        // the post-trigger samples; fired again (twice at most) if the capture does not end
        const auto filled = rp::cli::Deadline::after(nanos(double(p.pre) / p.rate) + std::chrono::milliseconds(2));
        while (!filled.expired()) {
            rp::cli::checkInterrupted();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        for (int shot = 0; !isDone(); ++shot) {
            hw.softwareTrigger();
            try {
                rp::cli::waitUntil(isDone, rp::cli::Deadline::after(nanos(postSeconds) + std::chrono::milliseconds(500)), "the end of the capture");
            } catch (const rp::cli::CliError& e) {
                if (e.error().code != Exit::Timeout || shot == 2) {
                    if (e.error().code == Exit::Timeout) {
                        fail(Exit::Hw, "The capture did not end after 3 software triggers", Json::object(), "check dmesg; rp-la --restore-fpga, then --load-fpga");
                    }
                    throw;
                }
            }
        }
    } else {
        // --timeout is the wait for the trigger: the samples of the capture come on top
        const auto deadline = p.timeout.infinite ? rp::cli::Deadline::never() : rp::cli::Deadline::after(p.timeout.value + nanos(double(p.pre + p.post) / p.rate));
        try {
            rp::cli::waitUntil(isDone, deadline, "the trigger");
        } catch (const rp::cli::CliError& e) {
            if (e.error().code == Exit::Timeout) {
                Json d = e.error().details;
                d["trigger"] = p.trigText;
                throw rp::cli::CliError(
                    rp::cli::Error{Exit::Timeout, "No trigger (" + p.trigText + ") in " + number(p.timeout.seconds()) + " s", "check the signal and the trigger, or a longer --timeout", d});
            }
            throw;
        }
    }
    waiter->thread.join();
    waiter->joined = true;
    const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    if (waiter->rc != 0) {
        fail(Exit::Hw, "librp-la: the capture failed (rp_WaitDataRLE " + std::to_string(waiter->rc.load()) + ")");
    }

    uint32_t words = 0;
    if (hw.capturedWords(words) != 0) {
        fail(Exit::Hw, "librp-la: no capture to read (rp_GetCapturedBlocksRLE)");
    }
    const size_t bytes = size_t(words) * 2;
    std::vector<uint8_t> buf;
    try {
        buf.resize(bytes);
    } catch (const std::bad_alloc&) {
        Json d = Json::object();
        d["bytes"] = uint64_t(bytes);
        fail(Exit::Hw, "Not enough memory for the capture (" + std::to_string(bytes) + " bytes)", d, "fewer samples");
    }
    uint64_t samples = 0;
    if (hw.readWords(buf.data(), buf.size(), words, samples) != 0) {
        fail(Exit::Hw, "librp-la: the capture could not be read (rp_GetValuesRLE)");
    }
    buf.resize(size_t(words) * 2);
    samples = samplesOf(buf.data(), buf.size());
    // the FPGA keeps pre + 1 samples before an edge: its first sample at the new level is the one after
    // the pre-trigger samples (measured on rp33 at decimation 1..64, both edges); the same for "now"
    const uint64_t trig = samples + 1 >= p.post ? samples + 1 - p.post : 0;
    if (samples < p.pre + p.post) {
        Json d = Json::object();
        d["samples"] = samples;
        d["asked"] = p.pre + p.post;
        out.warn("The capture holds " + std::to_string(samples) + " of " + std::to_string(p.pre + p.post) + " samples: the DMA ring overflowed, the oldest are lost", d);
    }

    out.set(la.rateHz, p.rate);
    out.set(la.decimation, uint64_t(p.dec));
    out.set(la.preSamples, p.pre);
    out.set(la.postSamples, p.post);
    out.set(la.samples, samples);
    out.set(la.words, uint64_t(words));
    out.set(la.triggerSample, trig);
    out.set(la.trigger, p.trigText);
    out.set(la.triggeredBy, p.now ? "software" : "trigger");
    out.set(la.mode, p.mode);
    out.set(la.waitedS, waited);
    out.set(la.durationS, double(samples) / p.rate);
    out.set(la.image, st.image.value_or(kImage));
    out.set(la.loadedImage, replaced ? Json(*replaced) : Json());

    const auto summary = summarize(buf.data(), buf.size());
    const auto timeOf = [&](std::optional<uint64_t> s) { return s ? Json((double(*s) - double(trig)) / p.rate) : Json(); };
    for (int l = 0; l < kLines; ++l) {
        const auto& x = summary.lines[l];
        const size_t i = static_cast<size_t>(l);
        out.set(la.lines.line, {i}, lineName(l));
        out.set(la.lines.pin, {i}, pinName(l));
        out.set(la.lines.first, {i}, uint64_t(x.first));
        out.set(la.lines.last, {i}, uint64_t(x.last));
        out.set(la.lines.rising, {i}, x.rising);
        out.set(la.lines.falling, {i}, x.falling);
        out.set(la.lines.firstEdgeS, {i}, timeOf(x.firstEdge));
        out.set(la.lines.lastEdgeS, {i}, timeOf(x.lastEdge));
        const auto period = x.periodSamples();
        out.set(la.lines.frequencyHz, {i}, period && *period > 0 ? Json(p.rate / *period) : Json());
        out.set(la.lines.dutyPct, {i}, samples ? 100.0 * double(x.highSamples) / double(samples) : 0.0);
    }
    decodeAll(p.decoders, buf.data(), buf.size(), p.rate, double(trig), hw, out, la.decoders, decSink.get());

    if (sink) {
        const auto put = [&](const std::string& s) { sink->write(s.data(), s.size()); };
        switch (sink->target().format) {
            case files::Format::Vcd:
                writeVcd(buf.data(), buf.size(), p.rate, trig,
                         "rp-la " + number(p.rate) + " Hz, trigger " + p.trigText + " at sample " + std::to_string(trig) + " (time " + number(double(trig) / p.rate) + " s)", put);
                break;
            case files::Format::Csv:
                writeChangesCsv(buf.data(), buf.size(), p.rate, trig, put);
                break;
            default:
                sink->write(buf.data(), buf.size());
                break;
        }
        list.add(sink->commit());
    }
    if (decSink) {
        list.add(decSink->commit());
    }

    if (!out.isJson()) {
        std::FILE* f = out.text();
        std::fprintf(f, "%llu samples at %s Hz (decimation %u), trigger %s at sample %llu, %.3f s\n", (unsigned long long)samples, number(p.rate).c_str(), p.dec, p.trigText.c_str(),
                     (unsigned long long)trig, waited);
        printLines(f, summary, p.rate, trig);
        const auto& dj = out.result()["decoders"];
        for (size_t i = 0; i < dj.size(); ++i) {
            std::fprintf(f, "%s: %llu items, %llu errors\n", p.decoders[i].text.c_str(), (unsigned long long)dj.at(i).at("packets").asUInt(),
                         (unsigned long long)dj.at(i).at("errors").asUInt());
        }
    }
    return 0;
}

auto decodeFile(const La& la, const Values& v, Output& out, LaHw& hw) -> int {
    for (const char* o : {"trigger", "post", "post_time", "pre_time", "load_fpga", "out", "decimation", "mode"}) {
        if (v.isExplicit(o)) {
            fail(Exit::Param, std::string("--") + o + " goes with a capture, not with --decode-file", detail(o), "--decode-file takes --in, --rate, --pre, --decode, --decoded-out");
        }
    }
    if (!v.has("in")) {
        fail(Exit::Param, "--decode-file needs --in FILE", detail("in"), "e.g. --in /root/cap.rle");
    }
    if (!v.has("rate")) {
        fail(Exit::Param, "--decode-file needs --rate: the sample rate of the capture", detail("rate"), "the capture.rate_hz of the rp-la that wrote it");
    }
    const double rate = v.get<double>("rate");
    std::vector<DecoderSpec> decoders;
    for (const auto& d : v.getAll<std::string>("decode")) {
        decoders.push_back(parseDecoder(d, rate));
    }
    if (decoders.empty()) {
        fail(Exit::Param, "--decode-file needs --decode", detail("decode"), "e.g. --decode uart:rx=DIN0,baud=115200");
    }
    files::FileList list(out, la.decodeOut);
    auto decSink = decodedSink(v);
    const std::string path = v.get<std::string>("in");
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        fail(Exit::Io, "Can not read " + path, detail("in", path));
    }
    std::vector<uint8_t> buf((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (buf.empty() || buf.size() % 2 != 0) {
        Json d = detail("in", path);
        d["bytes"] = uint64_t(buf.size());
        fail(Exit::Param, path + " is not an rle capture (" + std::to_string(buf.size()) + " bytes: words of 2 bytes)", d, "rp-la --out FILE.rle writes one");
    }
    const uint64_t samples = samplesOf(buf.data(), buf.size());
    const double trig = v.isExplicit("pre") ? double(v.get<uint64_t>("pre")) : 0.0;
    out.set(la.fileRateHz, rate);
    out.set(la.fileSamples, samples);
    out.set(la.fileWords, uint64_t(buf.size() / 2));
    decodeAll(decoders, buf.data(), buf.size(), rate, trig, hw, out, la.fileDecoders, decSink.get());
    if (decSink) {
        list.add(decSink->commit());
    }
    if (!out.isJson()) {
        const auto& dj = out.result()["decoders"];
        for (size_t i = 0; i < dj.size(); ++i) {
            std::fprintf(out.text(), "%s: %llu items, %llu errors\n", decoders[i].text.c_str(), (unsigned long long)dj.at(i).at("packets").asUInt(),
                         (unsigned long long)dj.at(i).at("errors").asUInt());
        }
    }
    return 0;
}

auto status(const La& la, Output& out, const Env& env) -> int {
    const auto st = board::readFpgaState(env.root);
    auto holders = board::fpgaHolders(st, kImage, kTool);
    for (const auto& h : st.locks) {
        if (h.details.at("subsystem").asString() == "la") {
            holders.push_back(h);
        }
    }
    out.set(la.stImage, st.image ? Json(*st.image) : Json());
    out.set(la.stLogicImage, st.image && st.base.value_or(*st.image) == kImage);
    out.set(la.stReady, holders.empty());
    out.set(la.stBusyBy, holders.empty() ? Json() : Json(holders.front().message));
    if (!out.isJson()) {
        std::fprintf(out.text(), "image %s: %s\n", st.image.value_or("none").c_str(), holders.empty() ? "ready" : holders.front().message.c_str());
    }
    return 0;
}

auto restore(const La& la, Output& out, const Env& env) -> int {
    std::optional<std::string> replaced;
    const auto st = board::loadFpga("v0.94", kTool, &replaced, env.root, env.runCommand);
    out.set(la.rsImage, st.image.value_or("v0.94"));
    out.set(la.rsPrevious, replaced ? Json(*replaced) : Json());
    if (!out.isJson()) {
        std::fprintf(out.text(), "%s\n", replaced ? ("v0.94 loaded (was " + *replaced + ")").c_str() : "v0.94 is loaded already");
    }
    return 0;
}

}  // namespace

auto run(const La& la, const board::Context& ctx, const Values& values, Output& out, LaHw& hw, const Env& env) -> int {
    const std::string& action = values.action();
    if (action == "status") {
        return status(la, out, env);
    }
    if (action == "restore_fpga") {
        return restore(la, out, env);
    }
    if (action == "decode_file") {
        return decodeFile(la, values, out, hw);
    }
    return capture(la, ctx, values, out, hw, env);
}

}  // namespace latool
