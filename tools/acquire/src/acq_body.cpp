/**
 * @brief The named form of acquire: set the inputs and the trigger, wait with a timeout, read the
 * samples once, summarize them, write them to a file or print them.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "acq_body.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "api250-12/rp-spi.h"
#include "options.h"
#include "rp-cli/fpga.h"
#include "rp-cli/locks.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/wait.h"
#include "rp.h"
#include "rp_hw_calib.h"

namespace acqtool {

namespace board = rp::cli::board;
namespace files = rp::cli::files;
namespace stats = rp::cli::stats;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;

namespace {

constexpr const char* kImage = "v0.94";

auto detail(const char* option, Json value = Json()) -> Json {
    Json d = Json::object();
    d["option"] = option;
    if (!value.isNull()) {
        d["value"] = value;
    }
    return d;
}

auto rpChannel(int ch) -> rp_channel_t {
    return static_cast<rp_channel_t>(ch - 1);
}

struct Trigger {
    rp_acq_trig_src_t source = RP_TRIG_SRC_NOW;
    int channel = 0;  // 1..4 of an input, 0 now, -1 external
};

auto triggerOf(const std::string& t) -> Trigger {
    if (t == "now") {
        return {RP_TRIG_SRC_NOW, 0};
    }
    const bool ext = t.rfind("ext_", 0) == 0;
    const std::string edge = t.substr(t.size() - 2);
    if (ext) {
        return {edge == "pe" ? RP_TRIG_SRC_EXT_PE : edge == "ne" ? RP_TRIG_SRC_EXT_NE : RP_TRIG_SRC_EXT_AE, -1};
    }
    const int ch = t[2] - '0';
    static const rp_acq_trig_src_t table[4][3] = {{RP_TRIG_SRC_CHA_PE, RP_TRIG_SRC_CHA_NE, RP_TRIG_SRC_CHA_AE},
                                                  {RP_TRIG_SRC_CHB_PE, RP_TRIG_SRC_CHB_NE, RP_TRIG_SRC_CHB_AE},
                                                  {RP_TRIG_SRC_CHC_PE, RP_TRIG_SRC_CHC_NE, RP_TRIG_SRC_CHC_AE},
                                                  {RP_TRIG_SRC_CHD_PE, RP_TRIG_SRC_CHD_NE, RP_TRIG_SRC_CHD_AE}};
    return {table[ch - 1][edge == "pe" ? 0 : edge == "ne" ? 1 : 2], ch};
}

// librp maps the FPGA registers; released on every way out. No reset of the board: the generator
// keeps running (generate -> acquire on a loop).
class Api {
   public:
    explicit Api(bool debug) {
        if (debug) {
            rp_EnableDebugReg();
        }
        RP_CLI_TRY(rp_InitReset(false));
    }
    ~Api() { rp_Release(); }
    Api(const Api&) = delete;
    auto operator=(const Api&) -> Api& = delete;
};

struct Channel {
    int ch = 1;
    bool hv = false;
    std::optional<bool> dc;  // null: no AC/DC on the model
    double scale = 0, offset = 0;
    std::vector<int16_t> counts;
};

auto selectedChannels(const board::Context& ctx, const Values& v) -> std::vector<int> {
    std::vector<int> all;
    for (const auto& c : board::adcChannels(ctx)) {
        all.push_back(std::stoi(c));
    }
    if (!v.isExplicit("channel")) {
        return all;
    }
    std::vector<int> picked;
    for (const auto& c : v.getAll<std::string>("channel")) {
        if (c == "all") {
            return all;
        }
        const int n = std::stoi(c);
        if (std::find(picked.begin(), picked.end(), n) == picked.end()) {
            picked.push_back(n);
        }
    }
    std::sort(picked.begin(), picked.end());
    return picked;
}

auto optionString(const Values& v, const std::string& name) -> std::optional<std::string> {
    if (v.isExplicit(name)) {
        return v.get<std::string>(name);
    }
    return std::nullopt;
}

// The scale of the calibrated counts of librp: volts = counts * fullScale / 2^(bits-1) * gain + offset
// (acq_GetDataV with cmn_convertToVoltSigned).
auto scaleOf(int ch, int bits) -> std::pair<double, double> {
    float fullScale = 0, gainV = 0, offset = 0;
    RP_CLI_TRY(rp_AcqGetGainV(rpChannel(ch), &gainV));
    RP_CLI_TRY(rp_AcqGetOffset(rpChannel(ch), &offset));
    RP_CLI_TRY_HP(rp_HPGetHWADCFullScale(&fullScale));
    return {static_cast<double>(fullScale) / std::ldexp(1.0, bits - 1) * gainV, offset};
}

}  // namespace

auto run(const Acquire& a, const board::Context& ctx, const Values& v, rp::cli::Output& out) -> int {
    if (!ctx.available()) {
        fail(Exit::Hw, ctx.problem() ? ctx.problem()->message : "The board model could not be read");
    }
    const board::BoardFacts& facts = ctx.facts();
    const uint64_t n = v.get<uint64_t>("samples");
    const uint64_t dec = v.get<uint64_t>("decimation");
    const uint64_t pre = v.get<uint64_t>("pre_trigger");
    const bool axi = v.has("axi");
    const bool bits16 = v.has("bits16");
    const bool calibration = v.get<bool>("calibration");
    const std::string trigName = v.get<std::string>("trigger");
    const Trigger trig = triggerOf(trigName);
    const double level = v.get<double>("level");
    board::requireDecimation(dec);
    if (!axi && n > board::kAdcBufferSamples) {
        fail(Exit::Range, "--samples " + std::to_string(n) + " is more than the 16384 of the acquisition buffer", detail("samples", n),
             "Use --axi for longer captures, or fewer samples.");
    }
    if (pre >= n) {
        fail(Exit::Range, "--pre-trigger " + std::to_string(pre) + " is not less than --samples " + std::to_string(n), detail("pre_trigger", pre),
             "The samples before the trigger are part of the capture: give fewer than --samples.");
    }
    if (trig.channel == 0 && pre > 0) {
        fail(Exit::Param, "--pre-trigger needs a trigger source other than now", detail("pre_trigger", pre), "Give --trigger, or leave --pre-trigger out.");
    }
    if (bits16 && !facts.adc16BitMode) {
        fail(Exit::Unsupported, facts.modelName + " has no 16 bit mode", detail("bits16"));
    }

    // the inputs
    std::vector<Channel> chans;
    for (const int ch : selectedChannels(ctx, v)) {
        Channel c;
        c.ch = ch;
        chans.push_back(c);
    }
    std::vector<bool> hv(facts.adcChannels, false);
    std::vector<bool> dc(facts.adcChannels, false);
    for (int i = 0; i < facts.adcChannels; ++i) {
        const std::string n1 = std::to_string(i + 1);
        if (facts.adcLvHv) {
            const auto g = optionString(v, "gain" + n1).value_or(optionString(v, "gain").value_or("lv"));
            hv[i] = g == "hv";
        }
        if (facts.adcAcDc) {
            const auto c = optionString(v, "coupling" + n1).value_or(optionString(v, "coupling").value_or("ac"));
            dc[i] = c == "dc";
        }
    }
    for (auto& c : chans) {
        c.hv = hv[c.ch - 1];
        if (facts.adcAcDc) {
            c.dc = dc[c.ch - 1];
        }
    }
    // the trigger level within the input range (librp would clamp it)
    if (trig.channel > 0) {
        if (const auto r = board::adcInputRange(ctx, trig.channel, hv[trig.channel - 1])) {
            rp::cli::requireInRange("level", level, *r, "the input range of input " + std::to_string(trig.channel));
        }
    } else if (trig.channel < 0) {
        if (const auto r = board::extTriggerLevel(ctx)) {
            rp::cli::requireInRange("level", level, *r, "the external trigger");
        } else if (v.isExplicit("level")) {
            fail(Exit::Unsupported, facts.modelName + " has no level for the external trigger (a logic input)", detail("level"),
                 "Leave --level out with an ext_ trigger.");
        }
    }

    const int bits = bits16 ? 16 : facts.adcBits;
    const double rate = static_cast<double>(facts.adcRateHz) / static_cast<double>(dec);
    const auto target = files::outputTarget(v, a.out);

    const auto start = std::chrono::steady_clock::now();
    const auto step = [&](const char* what) {
        char m[96];
        std::snprintf(m, sizeof(m), "%7.1f ms  %s", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), what);
        out.debug(m);
    };
    board::requireFpga(kImage, "acquire", &out);
    step("the FPGA is free");
    const auto lock = board::SubsystemLock::take("fast_adc", "acquire");
    Api api(v.has("debug_registers"));
    step("librp");

    // the ADC chip of the 250-12 is configured over SPI, as by the old tool
    if (getModel() == RP_250_12) {
        rp_spi_fpga::rp_spi_load_via_fpga("/opt/redpitaya/lib/configs/AD9613BCPZ-250.xml");
    }
    // the calibration first: read from the EEPROM once (0.8 s); the reset of the acquisition
    // below uses it instead of reading it again
    if (rp_CalibInit() != RP_HW_CALIB_OK) {
        fail(Exit::Hw, "Cannot read the calibration from the EEPROM (rp_CalibInit)", Json::object(), "Check it with 'calib -r'; --calibration false captures without it.");
    }
    step("the calibration read");
    // every setting of the acquisition to its default (averaging on, filters bypassed, no AXI, ...):
    // what a web application left does not change the capture
    RP_CLI_TRY(rp_AcqReset());
    step("the acquisition reset");

    uint32_t axiStart = 0, axiSize = 0;
    if (axi) {
        rp_AcqAxiGetMemoryRegion(&axiStart, &axiSize);
        // the DMA area is split between the inputs: axiSize / channels bytes each, 2 bytes a sample
        const uint64_t max = axiSize / (2ull * facts.adcChannels);
        if (max == 0) {
            fail(Exit::Unsupported, "No DMA buffer for --axi on this board (rp_AcqAxiGetMemoryRegion)", detail("axi"));
        }
        if (n > max) {
            fail(Exit::Range, "--samples " + std::to_string(n) + " is more than the " + std::to_string(max) + " the DMA buffer holds per input",
                 detail("samples", n), "Give at most " + std::to_string(max) + " samples.");
        }
        RP_CLI_TRY(rp_AcqResetFpga());
    }
    if (facts.adc16BitMode) {
        RP_CLI_TRY(rp_AcqSet16BitMode(bits16));
    }

    // calibration and the FPGA filters, as the old tool (the calibration was read before the reset)
    rp_calib_params_t calib = calibration ? rp_GetCalibrationSettings() : rp_GetDefaultUniCalibrationSettings();
    if (rp_HPGetFastADCIsFilterPresentOrDefault()) {
        if (!v.has("equalization")) {
            for (int i = 0; i < calib.fast_adc_count_1_1; ++i) {
                calib.fast_adc_filter_1_1[i].aa = 0;
                calib.fast_adc_filter_1_1[i].bb = 0;
            }
            for (int i = 0; i < calib.fast_adc_count_1_20; ++i) {
                calib.fast_adc_filter_1_20[i].aa = 0;
                calib.fast_adc_filter_1_20[i].bb = 0;
            }
        }
        if (!v.has("shaping")) {
            for (int i = 0; i < calib.fast_adc_count_1_1; ++i) {
                calib.fast_adc_filter_1_1[i].pp = 0;
                calib.fast_adc_filter_1_1[i].kk = 0xffffff;
            }
            for (int i = 0; i < calib.fast_adc_count_1_20; ++i) {
                calib.fast_adc_filter_1_20[i].pp = 0;
                calib.fast_adc_filter_1_20[i].kk = 0xffffff;
            }
        }
    }
    for (int i = 0; i < facts.adcChannels; ++i) {
        RP_CLI_TRY(rp_AcqSetBypassFilter(static_cast<rp_channel_t>(i), v.has("bypass")));
    }
    if (rp_CalibrationSetParams(calib) != RP_HW_CALIB_OK) {
        fail(Exit::Hw, "Cannot apply the calibration (rp_CalibrationSetParams)");
    }
    for (int i = 0; i < facts.adcChannels; ++i) {
        const auto c = static_cast<rp_channel_t>(i);
        if (rp_HPGetIsCalibInFPGAOrDefault()) {
            RP_CLI_TRY(rp_AcqSetCalibInFPGA(c));
        }
        if (facts.adcAcDc) {
            RP_CLI_TRY(rp_AcqSetAC_DC(c, dc[i] ? RP_DC : RP_AC));
        }
        if (facts.adcLvHv) {
            RP_CLI_TRY(rp_AcqSetGain(c, hv[i] ? RP_HIGH : RP_LOW));
        }
    }

    // the capture
    const auto trigCh = static_cast<rp_channel_t>(trig.channel > 0 ? trig.channel - 1 : 0);
    const uint32_t after = static_cast<uint32_t>(n - pre);
    if (axi) {
        RP_CLI_TRY(rp_AcqAxiSetDecimationFactor(static_cast<uint32_t>(dec)));
        for (int i = 0; i < facts.adcChannels; ++i) {
            const auto c = static_cast<rp_channel_t>(i);
            RP_CLI_TRY(rp_AcqAxiSetTriggerDelay(c, static_cast<int32_t>(after)));
            RP_CLI_TRY(rp_AcqAxiSetBufferSamples(c, axiStart + axiSize / static_cast<uint32_t>(facts.adcChannels) * static_cast<uint32_t>(i), static_cast<uint32_t>(n)));
            RP_CLI_TRY(rp_AcqAxiEnable(c, true));
        }
    }
    RP_CLI_TRY(rp_AcqSetDecimationFactor(static_cast<uint32_t>(dec)));
    RP_CLI_TRY(rp_AcqSetTriggerDelayDirect(after));
    if (trig.channel > 0) {
        RP_CLI_TRY(rp_AcqSetTriggerLevel(static_cast<rp_channel_trigger_t>(trig.channel - 1), static_cast<float>(level)));
    } else if (trig.channel < 0 && board::extTriggerLevel(ctx)) {
        RP_CLI_TRY(rp_SetExternalTriggerLevel(static_cast<float>(level)));
    }
    if (v.isExplicit("hysteresis")) {
        RP_CLI_TRY(rp_AcqSetTriggerHyst(static_cast<float>(v.get<double>("hysteresis"))));
    }

    const int adcChannels = facts.adcChannels;
    out.onCleanup("stop the acquisition", [axi, adcChannels] {
        rp_AcqStop();
        if (axi) {
            for (int i = 0; i < adcChannels; ++i) {
                rp_AcqAxiEnable(static_cast<rp_channel_t>(i), false);
            }
        }
    });

    step("set up");
    const auto deadline = rp::cli::Deadline::after(v.get<rp::cli::Duration>("timeout"));
    const auto t0 = std::chrono::steady_clock::now();
    RP_CLI_TRY(rp_AcqStart());
    if (pre > 0) {
        // the samples before the trigger must be in the buffer before the trigger is armed
        rp::cli::waitUntil(
            [&] {
                uint32_t count = 0;
                rp_AcqGetPreTriggerCounter(&count);
                return count >= pre;
            },
            deadline, "the samples before the trigger");
    }
    RP_CLI_TRY(rp_AcqSetTriggerSrc(trig.source));
    char what[96];
    std::snprintf(what, sizeof(what), "the trigger (%s at %g V)", trigName.c_str(), level);
    if (v.has("int")) {
        const auto waitInt = [&](int (*read)(int), const char* name) {
            for (;;) {
                rp::cli::checkInterrupted();
                if (deadline.expired()) {
                    rp::cli::waitUntil([] { return false; }, deadline, name);  // E_TIMEOUT with the details
                }
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline.remaining()).count();
                const int r = read(static_cast<int>(std::clamp<long long>(ms, 1, 100)));
                if (r == RP_OK) {
                    return;
                }
                if (r != RP_ETIM) {
                    RP_CLI_TRY(r);
                }
            }
        };
        waitInt(rp_AcqIntTriggerRead, what);
        waitInt(rp_AcqIntFillRead, "the end of the capture");
    } else {
        rp::cli::waitUntil(
            [&] {
                rp_acq_trig_state_t s = RP_TRIG_STATE_WAITING;
                rp_AcqGetTriggerState(&s);
                return s == RP_TRIG_STATE_TRIGGERED;
            },
            deadline, what);
        rp::cli::waitUntil(
            [&] {
                bool full = false;
                if (axi) {
                    rp_AcqAxiGetBufferFillState(trigCh, &full);
                } else {
                    rp_AcqGetBufferFillState(&full);
                }
                return full;
            },
            deadline, "the end of the capture");
    }
    RP_CLI_TRY(rp_AcqStop());
    step("captured");
    const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    // the samples: once, as calibrated counts; volts by their scale
    uint32_t pos = 0;
    if (axi) {
        RP_CLI_TRY(rp_AcqAxiGetWritePointerAtTrig(trigCh, &pos));
    } else {
        RP_CLI_TRY(rp_AcqGetWritePointerAtTrig(&pos));
    }
    if (!axi) {
        pos = static_cast<uint32_t>((pos + board::kAdcBufferSamples - pre) % board::kAdcBufferSamples);
    } else if (pre > 0) {
        pos = static_cast<uint32_t>(pos >= pre ? pos - pre : pos + n - pre);
    }
    for (auto& c : chans) {
        c.counts.assign(n, 0);
        uint32_t size = static_cast<uint32_t>(n);
        if (axi) {
            RP_CLI_TRY(rp_AcqAxiGetDataRaw(rpChannel(c.ch), pos, &size, c.counts.data()));
        } else if (calibration) {
            RP_CLI_TRY(rp_AcqGetDataRawWithCalib(rpChannel(c.ch), pos, &size, c.counts.data()));
        } else {
            RP_CLI_TRY(rp_AcqGetDataRaw(rpChannel(c.ch), pos, &size, c.counts.data()));
        }
        std::tie(c.scale, c.offset) = scaleOf(c.ch, bits);
        // the scale against the volts of librp on the first samples: a mismatch is fitted
        const uint32_t m = static_cast<uint32_t>(std::min<uint64_t>(n, 4096));
        std::vector<float> volts(m);
        uint32_t vsize = m;
        if (axi) {
            RP_CLI_TRY(rp_AcqAxiGetDataV(rpChannel(c.ch), pos, &vsize, volts.data()));
        } else {
            RP_CLI_TRY(rp_AcqGetDataV(rpChannel(c.ch), pos, &vsize, volts.data()));
        }
        double worst = 0;
        for (uint32_t i = 0; i < vsize; ++i) {
            worst = std::max(worst, std::fabs(c.counts[i] * c.scale + c.offset - volts[i]));
        }
        if (worst > 2 * std::fabs(c.scale) + 1e-6) {
            double sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (uint32_t i = 0; i < vsize; ++i) {
                sx += c.counts[i];
                sy += volts[i];
                sxx += static_cast<double>(c.counts[i]) * c.counts[i];
                sxy += static_cast<double>(c.counts[i]) * volts[i];
            }
            const double den = vsize * sxx - sx * sx;
            Json d = Json::object();
            d["channel"] = c.ch;
            d["difference_v"] = worst;
            if (den > 0) {
                c.scale = (vsize * sxy - sx * sy) / den;
                c.offset = (sy - c.scale * sx) / vsize;
                out.warn("input " + std::to_string(c.ch) + ": the counts of librp do not follow its volts by the expected scale; the scale was fitted", d);
            } else {
                out.warn("input " + std::to_string(c.ch) + ": the counts of librp do not follow its volts by the expected scale", d);
            }
        }
    }

    step("read");
    // the result
    const auto set = [&](rp::cli::FieldRef f, Json value) { out.set(f, std::move(value)); };
    set(a.samples, n);
    set(a.decimation, dec);
    set(a.rateHz, rate);
    set(a.trigger, trigName);
    set(a.levelV, level);
    set(a.preTrigger, pre);
    set(a.waitedS, waited);
    set(a.axi, axi);
    set(a.bits16, bits16);
    set(a.calibration, calibration);
    std::vector<stats::Summary> summaries;
    for (size_t i = 0; i < chans.size(); ++i) {
        const auto& c = chans[i];
        out.set(a.channel, {i}, c.ch);
        out.set(a.gain, {i}, facts.adcLvHv ? Json(c.hv ? "hv" : "lv") : Json());
        out.set(a.coupling, {i}, c.dc ? Json(*c.dc ? "dc" : "ac") : Json());
        summaries.push_back(stats::summarize(stats::Signal::counts(c.counts.data(), c.counts.size(), rate, c.scale, c.offset, bits)));
        stats::write(out, a.stats, i, summaries.back());
    }

    step("summarized");
    files::FileList list(out, a.out);
    if (target) {
        const uint64_t expected = target->format == files::Format::Bin ? 64 + 32 * chans.size() + chans.size() * (48 + 2 * n + 8)
                                                                        : (n + 1) * (16 + 16 * chans.size());
        auto sink = files::Sink::open(*target, expected);
        if (target->format == files::Format::Bin) {
            bin_lib::FileInfo info;
            info.source = bin_lib::Source::ADC;
            info.clock = facts.adcRateHz;
            info.decimation = static_cast<uint32_t>(dec);
            info.startTime = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            info.flags = trig.channel != 0 ? bin_lib::FILE_FLAG_TRIGGER_MODE : 0;
            for (const auto& c : chans) {
                bin_lib::ChannelInfo ci;
                ci.id = static_cast<uint8_t>(c.ch);
                ci.type = bin_lib::SampleType::INT16;
                ci.flags = static_cast<uint16_t>(bin_lib::CHANNEL_FLAG_SCALE | (calibration ? bin_lib::CHANNEL_FLAG_CALIBRATED : 0));
                ci.adcBits = static_cast<uint8_t>(bits);
                ci.gain = facts.adcLvHv ? (c.hv ? bin_lib::InputGain::HV : bin_lib::InputGain::LV) : bin_lib::InputGain::UNKNOWN;
                ci.voltsPerCount = static_cast<float>(c.scale);
                ci.offsetV = static_cast<float>(c.offset);
                info.channels.push_back(ci);
            }
            files::BinWriter w(*sink, info);
            for (size_t i = 0; i < chans.size(); ++i) {
                w.append(static_cast<uint8_t>(i), chans[i].counts.data(), n);
            }
        } else {
            std::vector<files::CsvWriter::Column> cols = {{"time", "s"}};
            for (const auto& c : chans) {
                cols.push_back({"ch" + std::to_string(c.ch), "V"});
            }
            files::CsvWriter w(*sink, cols);
            std::vector<double> row(cols.size());
            for (uint64_t s = 0; s < n; ++s) {
                rp::cli::checkInterrupted();
                row[0] = (static_cast<double>(s) - static_cast<double>(pre)) / rate;
                for (size_t i = 0; i < chans.size(); ++i) {
                    row[i + 1] = chans[i].counts[s] * chans[i].scale + chans[i].offset;
                }
                w.row(row.data(), row.size());
            }
            w.flush();
        }
        list.add(sink->commit());
    }

    if (!out.isJson()) {
        std::FILE* t = out.text();
        if (target) {
            // the samples went to the file: a summary per input
            std::fprintf(t, "%llu samples per input at %g Hz, trigger %s\n", static_cast<unsigned long long>(n), rate, trigName.c_str());
            for (size_t i = 0; i < chans.size(); ++i) {
                const auto& s = summaries[i];
                std::fprintf(t, "IN%d: min %.4f V, max %.4f V, mean %.4f V, rms %.4f V", chans[i].ch, s.minV, s.maxV, s.meanV, s.rmsV);
                if (s.frequencyHz) {
                    std::fprintf(t, ", %.6g Hz", *s.frequencyHz);
                }
                if (s.clippedSamples > 0) {
                    std::fprintf(t, ", %llu samples clipped", static_cast<unsigned long long>(s.clippedSamples));
                }
                std::fprintf(t, "\n");
            }
        } else {
            // as the old tool with -o: a line per sample, a column per input
            for (uint64_t s = 0; s < n; ++s) {
                for (size_t i = 0; i < chans.size(); ++i) {
                    std::fprintf(t, i == 0 ? "%f" : " %f", chans[i].counts[s] * chans[i].scale + chans[i].offset);
                }
                std::fputc('\n', t);
            }
        }
    }
    return 0;
}

}  // namespace acqtool
