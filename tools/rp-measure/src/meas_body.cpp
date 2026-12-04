/**
 * @brief rp-measure: the stimulus on an output, the inputs captured from its start, the tone of
 * every input at the stimulus frequency against the reference, the delay of its first crossing.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "meas_body.h"

#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <optional>
#include <vector>

#include "acq_core.h"
#include "gen_core.h"
#include "gen_state.h"
#include "measure.h"
#include "rp-cli/fpga.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/wait.h"
#include "session.h"

namespace meastool {

namespace board = rp::cli::board;
namespace files = rp::cli::files;
namespace stats = rp::cli::stats;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;
using rp::scope::rpChannel;

namespace {

auto detail(const char* option, Json value = Json()) -> Json {
    Json d = Json::object();
    d["option"] = option;
    if (!value.isNull()) {
        d["value"] = value;
    }
    return d;
}

auto optionString(const Values& v, const std::string& name) -> std::optional<std::string> {
    if (v.isExplicit(name)) {
        return v.get<std::string>(name);
    }
    return std::nullopt;
}

// The least decimation of the acquisition (1, 2, 4, 8, 16, 17, ...) that is not below `least`.
auto decimationAtLeast(double least) -> uint64_t {
    for (const uint64_t d : {1, 2, 4, 8, 16}) {
        if (least <= static_cast<double>(d)) {
            return d;
        }
    }
    return static_cast<uint64_t>(std::ceil(least - 1e-9));
}

struct Result {
    int ch = 1;
    std::optional<rp::scope::Tone> tone;
    std::optional<double> gain, phaseShift, delay;
    stats::Summary summary;
};

}  // namespace

auto run(const Measure& m, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    if (!ctx.available()) {
        fail(Exit::Hw, ctx.problem() ? ctx.problem()->message : "The board model could not be read");
    }
    board::requireFeature(ctx, board::Feature::Dac);
    const board::BoardFacts& facts = ctx.facts();

    // --- the stimulus, checked before the board is touched
    const int outCh = std::stoi(v.get<std::string>("channel"));
    const std::string wave = v.get<std::string>("wave");
    const double freq = v.get<double>("freq");
    const double vpp = v.get<double>("amplitude");
    const double offset = v.get<double>("offset");
    const double phase = v.get<double>("phase");
    if (freq <= 0) {
        fail(Exit::Range, "--freq must be above 0 Hz", detail("freq", freq));
    }
    board::requireAmplitudeAndOffset(ctx, outCh, vpp / 2, offset);
    std::optional<uint64_t> burst;
    if (v.has("burst_count")) {
        burst = v.get<uint64_t>("burst_count");
    }

    // --- the inputs
    std::vector<int> inputs;
    std::vector<int> all;
    for (const auto& c : board::adcChannels(ctx)) {
        all.push_back(std::stoi(c));
    }
    if (v.isExplicit("input")) {
        for (const auto& c : v.getAll<std::string>("input")) {
            if (c == "all") {
                inputs = all;
                break;
            }
            if (std::find(inputs.begin(), inputs.end(), std::stoi(c)) == inputs.end()) {
                inputs.push_back(std::stoi(c));
            }
        }
    } else {
        inputs = all;
    }
    const std::string reference = v.get<std::string>("reference");
    std::optional<int> refInput;
    if (reference != "nominal") {
        refInput = std::stoi(reference);
        if (std::find(inputs.begin(), inputs.end(), *refInput) == inputs.end()) {
            inputs.push_back(*refInput);  // measured too: the others are against it
        }
    }
    std::sort(inputs.begin(), inputs.end());

    // --- the capture: from --periods (or the burst) the decimation, unless given
    const double adcRate = static_cast<double>(facts.adcRateHz);
    const uint64_t n = v.get<uint64_t>("samples");
    const double preTime = v.has("pre_trigger_time") ? v.get<rp::cli::Duration>("pre_trigger_time").seconds() : 0.0;
    const uint64_t periodsWanted = burst ? std::min<uint64_t>(*burst, v.get<uint64_t>("periods")) : v.get<uint64_t>("periods");
    uint64_t dec = 1;
    if (v.has("decimation")) {
        dec = v.get<uint64_t>("decimation");
        board::requireDecimation(dec);
    } else {
        // the periods and the time before the start in the n samples
        dec = decimationAtLeast((static_cast<double>(periodsWanted) / freq + preTime) * adcRate / static_cast<double>(n));
        if (dec > 65536) {
            fail(Exit::Range,
                 rp::cli::formatSi(freq, "Hz") + " is too low for " + std::to_string(periodsWanted) + " periods in " + std::to_string(n) + " samples",
                 detail("freq", freq), "Give fewer --periods.");
        }
    }
    const double rate = adcRate / static_cast<double>(dec);
    if (rate / freq < 4) {
        fail(Exit::Range, rp::cli::formatSi(freq, "Hz") + " is above a quarter of the sample rate " + rp::cli::formatSi(rate, "Hz"), detail("freq", freq),
             v.has("decimation") ? "Give a smaller --decimation." : "The inputs can not sample it well enough.");
    }
    const uint64_t pre = static_cast<uint64_t>(std::llround(preTime * rate));
    if (pre >= n) {
        fail(Exit::Range, "--pre-trigger-time takes the whole capture", detail("pre_trigger_time"));
    }
    if (rp::scope::wholePeriods(n - pre, rate, freq) < 1) {
        fail(Exit::Range, "The capture after the start holds less than one period of " + rp::cli::formatSi(freq, "Hz"), detail("decimation", dec),
             "Leave --decimation out, or give a larger one.");
    }

    rp::scope::Plan p;
    p.n = n;
    p.dec = dec;
    p.pre = pre;
    p.bufferSamples = static_cast<uint32_t>(n);
    p.calibration = v.get<bool>("calibration");
    p.trigName = "awg_pe";
    p.trig = rp::scope::triggerOf(p.trigName);
    p.bits = facts.adcBits;
    p.rate = rate;
    p.timeout = v.get<rp::cli::Duration>("timeout");
    p.hv.assign(static_cast<size_t>(facts.adcChannels), false);
    p.dc.assign(static_cast<size_t>(facts.adcChannels), false);
    for (int i = 0; i < facts.adcChannels; ++i) {
        const std::string n1 = std::to_string(i + 1);
        if (facts.adcLvHv) {
            p.hv[static_cast<size_t>(i)] = optionString(v, "gain" + n1).value_or(optionString(v, "gain").value_or("lv")) == "hv";
        }
        if (facts.adcAcDc) {
            p.dc[static_cast<size_t>(i)] = optionString(v, "coupling" + n1).value_or(optionString(v, "coupling").value_or("ac")) == "dc";
        }
    }
    for (const int ch : inputs) {
        rp::scope::Channel c;
        c.ch = ch;
        c.hv = p.hv[static_cast<size_t>(ch - 1)];
        if (facts.adcAcDc) {
            c.dc = p.dc[static_cast<size_t>(ch - 1)];
        }
        p.chans.push_back(c);
    }
    const auto target = files::outputTarget(v, m.out);

    // --- the board: both locks, librp once
    const auto step = rp::scope::stepper(out);
    board::requireFpga(rp::scope::kImage, "rp-measure", &out, api.root());
    rp::scope::holdLock("fast_dac", "rp-measure", out, api.root());
    rp::scope::holdLock("fast_adc", "rp-measure", out, api.root());
    rp::scope::initApi(api, v.has("debug_registers"), out);
    step("librp");

    // the trigger of the generator comes from output 1 only: a stimulus on output 2 restarts output 1 with it
    if (outCh == 2) {
        bool on = false;
        rp_trig_src_t src = RP_GEN_TRIG_SRC_INTERNAL;
        RP_CLI_TRY(api.GenOutIsEnabled(RP_CH_1, &on));
        RP_CLI_TRY(api.GenGetTriggerSource(RP_CH_1, &src));
        if (on && src != RP_GEN_TRIG_SRC_INTERNAL) {
            fail(Exit::Param, "Output 1 is on and waits for an external trigger; a stimulus on output 2 needs the trigger of output 1", detail("channel", 2),
                 "Stop output 1 (rp-generate --stop -c 1) or measure on output 1.");
        }
        if (on) {
            out.warn("Output 1 is on: it starts over with the stimulus of output 2 (the trigger of the generator comes from output 1)");
        } else {
            RP_CLI_TRY(api.GenTriggerSource(RP_CH_1, RP_GEN_TRIG_SRC_INTERNAL));
        }
    }

    // the acquisition first (it reads the calibration from the EEPROM once), then the output
    rp::scope::setupCapture(p, ctx, out, api, step);
    if (api.applyGenCalibration(p.calibration) != 0) {
        fail(Exit::Hw, "Cannot apply the calibration of the outputs (rp_CalibrationSetParams)");
    }
    rp::scope::OutputConfig o;
    o.channel = outCh;
    o.wave = wave;
    o.vpp = vpp;
    o.offset = offset;
    o.freq = freq;
    o.phase = phase;
    if (burst) {
        o.burstCount = burst;
    }
    auto keepOn = std::make_shared<bool>(false);
    out.onCleanup("turn output " + std::to_string(outCh) + " off", [&api, outCh, keepOn] {
        if (!*keepOn) {
            try {
                rp::scope::stopOutput(api, outCh);
            } catch (...) {  // NOLINT: the cleanup goes on
            }
        }
    });
    rp::scope::configureOutput(api, ctx, o);
    step("the output set");

    // arm by the trigger of the generator, then start the stimulus: its start is sample `pre`
    const auto start = [&api, outCh] {
        RP_CLI_TRY(api.GenOutEnable(rpChannel(outCh)));
        if (outCh == 1) {
            RP_CLI_TRY(api.GenResetTrigger(RP_CH_1));
        } else {
            // one register write starts both: output 1 gives the trigger, output 2 the stimulus
            RP_CLI_TRY(api.GenResetChannelSM(RP_CH_1));
            RP_CLI_TRY(api.GenResetChannelSM(RP_CH_2));
            RP_CLI_TRY(api.GenTriggerOnlyBoth());
        }
    };
    const auto shot = rp::scope::shoot(p, api, out, true, start);
    step("captured");
    const bool keep = v.has("keep");
    *keepOn = keep;
    if (!keep) {
        rp::scope::stopOutput(api, outCh);
    }

    // --- the analysis: whole periods from the start (a burst: its periods only)
    std::vector<Result> results;
    size_t end = p.n;
    if (burst) {
        end = std::min<size_t>(p.n, p.pre + static_cast<size_t>(std::llround(static_cast<double>(*burst) * rate / freq)));
    }
    for (const auto& c : p.chans) {
        Result r;
        r.ch = c.ch;
        r.tone = rp::scope::toneAt(c.counts.data(), end, p.pre, c.scale, rate, freq);
        r.delay = rp::scope::firstCrossing(c.counts.data(), p.n, p.pre, rate);
        r.summary = stats::summarize(stats::Signal::counts(c.counts.data(), c.counts.size(), rate, c.scale, c.offset, p.bits));
        results.push_back(r);
    }
    // the reference: an input, or the given sine (A sin(wt + phase) = A cos(wt + phase - 90))
    std::optional<rp::scope::Tone> ref;
    if (refInput) {
        for (const auto& r : results) {
            if (r.ch == *refInput) {
                ref = r.tone;
            }
        }
    } else if (wave == "sine") {
        rp::scope::Tone t;
        t.amplitudeV = vpp / 2;
        t.phaseDeg = rp::scope::wrapDeg(phase - 90.0);
        ref = t;
    }
    for (auto& r : results) {
        if (ref && r.tone && ref->amplitudeV > 0) {
            r.gain = r.tone->amplitudeV / ref->amplitudeV;
            r.phaseShift = rp::scope::wrapDeg(r.tone->phaseDeg - ref->phaseDeg);
        }
        // a sine: the delay is the phase it lags (within half a period, a lead negative); another waveform: the 50 % point
        // of its first move (a sine from its middle has no clear edge)
        if (wave == "sine") {
            r.delay = ref && r.tone ? std::optional<double>(rp::scope::phaseDelay(r.tone->phaseDeg, ref->phaseDeg, freq)) : std::nullopt;
        }
    }

    // --- the state of the output for rp-generate --status
    rp::scope::ChannelState s;
    s.channel = outCh;
    s.enabled = keep;
    s.waveform = wave;
    s.frequencyHz = freq;
    s.amplitudeVpp = keep ? vpp : 0.0;
    s.offsetV = keep ? offset : 0.0;
    s.phaseDeg = phase;
    s.trigger = "internal";
    if (burst) {
        s.burstCount = burst;
        s.burstRepetitions = 1;
    }
    s.calibration = p.calibration;
    s.setBy = "rp-measure (pid " + std::to_string(::getpid()) + ")";
    s.setAt = static_cast<int64_t>(std::time(nullptr));
    if (!rp::scope::writeState(s, api.root())) {
        out.warn("Cannot write /run/redpitaya/rp-generate: rp-generate --status will not know this setting");
    }

    // --- the result
    const uint64_t windowPeriods = !results.empty() && results.front().tone ? results.front().tone->periods : 0;
    const double windowS = !results.empty() && results.front().tone ? static_cast<double>(results.front().tone->samples) / rate : 0.0;
    out.set(m.channel, static_cast<uint64_t>(outCh));
    out.set(m.waveform, wave);
    out.set(m.frequencyHz, freq);
    out.set(m.amplitudeVpp, vpp);
    out.set(m.offsetV, offset);
    out.set(m.phaseDeg, phase);
    out.set(m.burstCount, burst ? Json(*burst) : Json());
    out.set(m.kept, keep);
    out.set(m.samples, p.n);
    out.set(m.decimation, p.dec);
    out.set(m.rateHz, rate);
    out.set(m.preTrigger, p.pre);
    out.set(m.windowPeriods, windowPeriods);
    out.set(m.windowS, windowS);
    out.set(m.reference, refInput ? "input " + std::to_string(*refInput) : std::string("nominal"));
    for (size_t i = 0; i < results.size(); ++i) {
        const auto& r = results[i];
        const auto& c = p.chans[i];
        const auto num = [](const std::optional<double>& x) { return x ? Json(*x) : Json(); };
        out.set(m.input, {i}, static_cast<uint64_t>(r.ch));
        out.set(m.range, {i}, facts.adcLvHv ? Json(c.hv ? "hv" : "lv") : Json());
        out.set(m.coupling, {i}, c.dc ? Json(*c.dc ? "dc" : "ac") : Json());
        out.set(m.amplitudeV, {i}, r.tone ? r.tone->amplitudeV : 0.0);
        out.set(m.phase, {i}, r.tone ? r.tone->phaseDeg : 0.0);
        out.set(m.gain, {i}, num(r.gain));
        out.set(m.gainDb, {i}, r.gain && *r.gain > 0 ? Json(20 * std::log10(*r.gain)) : Json());
        out.set(m.phaseShiftDeg, {i}, num(r.phaseShift));
        out.set(m.delayS, {i}, num(r.delay));
        stats::write(out, m.stats, i, r.summary);
    }
    (void)shot;

    // --- the samples to a file: the time from the start of the stimulus
    files::FileList list(out, m.out);
    if (target) {
        const uint64_t expected = target->format == files::Format::Bin ? 64 + 32 * p.chans.size() + p.chans.size() * (48 + 2 * n + 8)
                                                                        : (n + 1) * (16 + 16 * p.chans.size());
        auto sink = files::Sink::open(*target, expected);
        if (target->format == files::Format::Bin) {
            files::BinWriter w(*sink, rp::scope::binInfo(p, facts));
            for (size_t i = 0; i < p.chans.size(); ++i) {
                w.append(static_cast<uint8_t>(i), p.chans[i].counts.data(), n);
            }
        } else {
            std::vector<files::CsvWriter::Column> cols = {{"time", "s"}};
            for (const auto& c : p.chans) {
                cols.push_back({"ch" + std::to_string(c.ch), "V"});
            }
            files::CsvWriter w(*sink, cols);
            std::vector<double> row(cols.size());
            for (uint64_t k = 0; k < n; ++k) {
                rp::cli::checkInterrupted();
                row[0] = (static_cast<double>(k) - static_cast<double>(p.pre)) / rate;
                for (size_t i = 0; i < p.chans.size(); ++i) {
                    row[i + 1] = p.chans[i].counts[k] * p.chans[i].scale + p.chans[i].offset;
                }
                w.row(row.data(), row.size());
            }
            w.flush();
        }
        list.add(sink->commit());
    }

    if (!out.isJson()) {
        std::FILE* t = out.text();
        std::fprintf(t, "Output %d: %s %s %s%s; %llu samples at %s (decimation %llu), %llu periods in the window\n", outCh, wave.c_str(),
                     rp::cli::formatSi(freq, "Hz").c_str(), rp::cli::formatSi(vpp, "Vpp").c_str(), burst ? (", bursts of " + std::to_string(*burst)).c_str() : "",
                     static_cast<unsigned long long>(n), rp::cli::formatSi(rate, "Hz").c_str(), static_cast<unsigned long long>(dec),
                     static_cast<unsigned long long>(windowPeriods));
        for (const auto& r : results) {
            std::fprintf(t, "IN%d: %.4f V at %s", r.ch, r.tone ? r.tone->amplitudeV : 0.0, rp::cli::formatSi(freq, "Hz").c_str());
            if (r.gain) {
                std::fprintf(t, ", gain %.4f (%+.2f dB), phase %+.2f deg", *r.gain, *r.gain > 0 ? 20 * std::log10(*r.gain) : 0.0, r.phaseShift.value_or(0));
            }
            if (r.delay) {
                std::fprintf(t, ", delay %s", rp::cli::formatSi(*r.delay, "s").c_str());
            }
            std::fprintf(t, "%s\n", refInput && r.ch == *refInput ? " (reference)" : "");
        }
    }
    return 0;
}

}  // namespace meastool
