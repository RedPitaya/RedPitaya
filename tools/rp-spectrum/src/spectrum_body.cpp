/**
 * @brief rp-spectrum: the measurement of the old tool (tools/spectrum) step by step,
 * with the checks of rp-cli around it: the FPGA owner and the fast_adc lock first, a deadline for
 * every capture, the acquisition stopped and librp released on any ending.
 *
 * The numbers are those of the old tool: the same decimation, trigger delay, window, FFT and
 * conversion of rp-dsp, the same peaks ("peak" of the last capture of a measurement, "peak summary"
 * the highest of all captures). The averaged spectrum is the mean of the dB values of all captures
 * (the old tool divides the sum of every measurement by 10 only; the same for --count 1).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "spectrum_body.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "math/rp_dsp.h"
#include "rp-cli/fpga.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/wait.h"
#include "rp.h"
#include "session.h"

namespace spectool {

namespace board = rp::cli::board;
namespace files = rp::cli::files;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::Values;
using rp_dsp_api::cdsp_data_t;

namespace {

constexpr uint32_t kSignalPeriods = 16;  // NUM_SIGNAL_PERIODS of the old tool
constexpr uint32_t kMaxDecimation = 65536;
constexpr int kAverages = 10;

// The units of rp-dsp in the order of the text of -v.
struct Unit {
    rp_dsp_api::mode_t mode;
    const char* name;
};
constexpr Unit kUnits[] = {{rp_dsp_api::DBM, "dBm"}, {rp_dsp_api::VOLT, "V"},     {rp_dsp_api::DBU, "dBu"}, {rp_dsp_api::DBV, "dBV"},
                           {rp_dsp_api::DBuV, "dBuV"}, {rp_dsp_api::MW, "mW"}, {rp_dsp_api::DBW, "dBW"}};

struct Plan {
    float minHz = 0;
    float maxHz = 0;
    std::string window;
    rp_dsp_api::window_mode_t windowMode = rp_dsp_api::HANNING;
    uint32_t count = 1;
    int averages = kAverages;
    uint32_t decimation = 1;
    bool clamped = false;
    bool csv = false;
    bool csvLimit = false;
    bool values = false;
    rp::cli::Duration timeout;
};

auto detail(const char* option, Json value = Json()) -> Json {
    Json d = Json::object();
    d["option"] = option;
    if (!value.isNull()) {
        d["value"] = value;
    }
    return d;
}

auto makePlan(const board::BoardFacts& facts, const Values& v) -> Plan {
    Plan p;
    // float as the old tool (std::stof) - the decimation and the range of the peak search follow it
    p.minHz = static_cast<float>(v.get<double>("min"));
    p.maxHz = static_cast<float>(v.has("max") ? v.get<double>("max") : static_cast<double>(facts.spectrumMaxHz));
    if (p.minHz >= p.maxHz) {
        Json d = detail("min", static_cast<double>(p.minHz));
        d["max_hz"] = static_cast<double>(p.maxHz);
        fail(Exit::Param, "--min (" + rp::cli::formatSi(p.minHz, "Hz") + ") must be below --max (" + rp::cli::formatSi(p.maxHz, "Hz") + ")", d,
             "Give a lower --min or a higher --max.");
    }
    p.window = v.get<std::string>("window");
    const auto& names = windowNames();
    p.windowMode = static_cast<rp_dsp_api::window_mode_t>(std::find(names.begin(), names.end(), p.window) - names.begin());
    p.count = static_cast<uint32_t>(v.get<uint64_t>("count"));
    p.averages = v.get<bool>("average") && !v.has("no_average") ? kAverages : 1;
    p.csv = v.has("csv");
    p.csvLimit = v.has("csv_limit");
    p.values = v.has("values");
    if (p.csv && p.count != 1) {
        fail(Exit::Param, "--count can not be used with --csv", detail("count", uint64_t(p.count)), "The CSV is the averaged spectrum of one measurement: leave --count out.");
    }
    p.timeout = v.get<rp::cli::Duration>("timeout");
    p.decimation = decimationFor(facts.adcRateHz, p.maxHz);
    const float exact = static_cast<float>(facts.adcRateHz) / (p.maxHz * 2 * kSignalPeriods);
    p.clamped = exact > static_cast<float>(kMaxDecimation);
    return p;
}

// The in-range points of the frequency vector as the old tool selects them.
auto inRange(const std::vector<cdsp_data_t>& freq, uint32_t length, const Plan& p) -> std::vector<uint32_t> {
    std::vector<uint32_t> idx;
    for (uint32_t i = 0; i < length && i < freq.size(); ++i) {
        if (freq[i] >= p.minHz && freq[i] <= p.maxHz) {
            idx.push_back(i);
        }
    }
    return idx;
}

auto median(std::vector<double> values) -> double {
    const size_t n = values.size();
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(n / 2), values.end());
    const double hi = values[n / 2];
    if (n % 2 == 1) {
        return hi;
    }
    return (hi + *std::max_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(n / 2))) / 2;
}

// The text of a peak of the last capture, as the old tool prints it after a measurement.
auto printPeaks(std::FILE* t, const rp_dsp_api::data_t& data, int channels, bool values) -> void {
    const auto& r = data.m_converted;
    for (int ch = 0; ch < channels; ++ch) {
        if (values) {
            for (const auto& u : kUnits) {
                std::fprintf(t, "ch%d peak summary: %.6f Hz, %.6f %s\n", ch + 1, static_cast<double>(r.m_peak_freq[u.mode][ch]), static_cast<double>(r.m_peak_power[u.mode][ch]),
                             u.name);
            }
        } else {
            std::fprintf(t, "ch%d peak: %.3f Hz, %.3f dB\n", ch + 1, static_cast<double>(r.m_peak_freq[rp_dsp_api::DBM][ch]),
                         static_cast<double>(r.m_peak_power[rp_dsp_api::DBM][ch]));
        }
    }
}

// One capture as the old tool takes it: the trigger now, the buffer full, the volts of every input
// from the write pointer at the trigger.
auto capture(rp::scope::Hw& api, const Plan& p, int channels, uint32_t adcRateHz, rp_dsp_api::data_t& data) -> void {
    RP_CLI_TRY(api.AcqSetDecimationFactor(p.decimation));
    // rp_AcqSetTriggerDelay(ADC_BUFFER_SIZE / 2) of the old tool: the zero offset of librp is half a buffer
    RP_CLI_TRY(api.AcqSetTriggerDelayDirect(ADC_BUFFER_SIZE));
    RP_CLI_TRY(api.AcqStart());
    std::this_thread::sleep_for(std::chrono::microseconds(10));
    RP_CLI_TRY(api.AcqSetTriggerSrc(RP_TRIG_SRC_NOW));
    // the capture takes its length; the timeout is the time beyond it
    const double length = static_cast<double>(ADC_BUFFER_SIZE) * p.decimation / adcRateHz;
    const auto deadline = p.timeout.infinite ? rp::cli::Deadline::never()
                                                 : rp::cli::Deadline::after(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                       std::chrono::duration<double>(length + p.timeout.seconds())));
    rp::cli::waitUntil(
        [&] {
            rp_acq_trig_state_t state = RP_TRIG_STATE_WAITING;
            RP_CLI_TRY(api.AcqGetTriggerState(&state));
            return state == RP_TRIG_STATE_TRIGGERED;
        },
        deadline, "the trigger");
    rp::cli::waitUntil(
        [&] {
            bool full = false;
            RP_CLI_TRY(api.AcqGetBufferFillState(&full));
            return full;
        },
        deadline, "the full buffer");
    RP_CLI_TRY(api.AcqStop());
    uint32_t pos = 0;
    RP_CLI_TRY(api.AcqGetWritePointerAtTrig(&pos));
    for (int ch = 0; ch < channels; ++ch) {
        uint32_t size = ADC_BUFFER_SIZE;
        RP_CLI_TRY(api.AcqGetDataV(static_cast<rp_channel_t>(ch), pos, &size, data.m_in[static_cast<size_t>(ch)].data()));
    }
}

}  // namespace

auto decimationFor(uint32_t adcRateHz, float maxHz) -> uint32_t {
    const float q = static_cast<float>(adcRateHz) / (maxHz * 2 * kSignalPeriods);
    if (!(q < static_cast<float>(kMaxDecimation))) {
        return kMaxDecimation;
    }
    const int d = static_cast<int>(q);
    if (d >= 16) {
        return static_cast<uint32_t>(d);
    }
    return d >= 8 ? 8 : d >= 4 ? 4 : d >= 2 ? 2 : 1;
}

auto run(const Spectrum& s, const board::Context& ctx, const Values& v, rp::cli::Output& out, rp::scope::Hw& api) -> int {
    if (!ctx.available()) {
        fail(Exit::Hw, ctx.problem() != nullptr ? ctx.problem()->message : "The board model could not be read");
    }
    const board::BoardFacts& facts = ctx.facts();
    const Plan p = makePlan(facts, v);
    const int channels = facts.adcChannels;
    if (p.clamped) {
        out.warn("--max " + rp::cli::formatSi(p.maxHz, "Hz") + " needs a decimation above 65536: the captures use 65536, the spectrum reaches lower",
                 detail("max", static_cast<double>(p.maxHz)));
    }

    // every check of the file before the board is touched; at most 8192 points per input
    const auto target = files::outputTarget(v, s.out);
    std::unique_ptr<files::Sink> sink;
    if (target) {
        const uint64_t points = ADC_BUFFER_SIZE / 2;
        const uint64_t n = static_cast<uint64_t>(channels);
        const uint64_t bins = target->format == files::Format::BinFreq ? n + 1 : n;
        const uint64_t expected = target->format != files::Format::Csv ? 64 + 32 * bins + bins * (48 + 4 * points + 8) : (points + 1) * (16 + 48 * n);
        sink = files::Sink::open(*target, expected);
    }

    // the board: the owner of the FPGA, the lock, librp (no reset of the board, as spectrum -t)
    board::requireFpga(rp::scope::kImage, "rp-spectrum", &out, api.root());
    rp::scope::holdLock("fast_adc", "rp-spectrum", out, api.root());
    rp::scope::initApi(api, false, out);
    out.onCleanup("stop the acquisition", [&api] { api.AcqStop(); });
    out.debug("the board is free, librp is initialized");

    rp_dsp_api::CDSP dsp(static_cast<uint8_t>(channels), ADC_BUFFER_SIZE, facts.adcRateHz);
    if (dsp.window_init(p.windowMode) != 0) {
        fail(Exit::Internal, "rp-dsp: the window function " + p.window + " could not be made");
    }
    if (dsp.fftInit() != 0) {
        fail(Exit::Internal, "rp-dsp: the FFT could not be prepared");
    }
    std::unique_ptr<rp_dsp_api::data_t> data(dsp.createData());
    if (!data) {
        fail(Exit::Internal, "rp-dsp: no memory for the data");
    }
    const uint32_t length = dsp.getOutSignalMaxLength();

    RP_CLI_TRY(api.AcqReset());
    // every input; a model without the filters may refuse it
    for (int c = 0; c < channels; ++c) {
        (void)api.AcqSetBypassFilter(static_cast<rp_channel_t>(c), true);
    }

    const auto ch = static_cast<size_t>(channels);
    std::vector<std::vector<double>> sum(ch, std::vector<double>(length, 0.0));
    std::vector<std::vector<cdsp_data_t>> lo(ch), hi(ch);
    std::vector<cdsp_data_t> peakDbm(ch, std::numeric_limits<cdsp_data_t>::lowest());
    std::vector<cdsp_data_t> peakHz(ch, std::numeric_limits<cdsp_data_t>::lowest());
    bool first = true;
    uint64_t captures = 0;
    std::FILE* t = out.isJson() ? nullptr : out.text();
    const bool peakLines = t != nullptr && (target || (!p.csv && !p.csvLimit));
    const auto& f = s.f;

    for (uint32_t k = 0; k < p.count; ++k) {
        for (int a = 0; a < p.averages; ++a) {
            rp::cli::checkInterrupted();
            capture(api, p, channels, facts.adcRateHz, *data);
            dsp.windowFilter(data.get());
            if (dsp.fft(data.get()) != 0) {
                fail(Exit::Internal, "rp-dsp: the FFT failed");
            }
            dsp.prepareFreqVector(data.get(), static_cast<float>(p.decimation));
            dsp.decimate(data.get(), length, length);
            dsp.cnvToMetric(data.get(), p.decimation, static_cast<uint32_t>(p.minHz), static_cast<uint32_t>(p.maxHz));
            const auto& r = data->m_converted;
            for (size_t c = 0; c < ch; ++c) {
                const auto& dbm = r.m_result[rp_dsp_api::DBM][c];
                if (first) {
                    lo[c].assign(dbm.begin(), dbm.begin() + length);
                    hi[c].assign(dbm.begin(), dbm.begin() + length);
                } else {
                    for (uint32_t i = 0; i < length; ++i) {
                        lo[c][i] = std::min(lo[c][i], dbm[i]);
                        hi[c][i] = std::max(hi[c][i], dbm[i]);
                    }
                }
                for (uint32_t i = 0; i < length; ++i) {
                    sum[c][i] += dbm[i];
                }
                if (r.m_peak_power[rp_dsp_api::DBM][c] >= peakDbm[c]) {
                    peakDbm[c] = r.m_peak_power[rp_dsp_api::DBM][c];
                    peakHz[c] = r.m_peak_freq[rp_dsp_api::DBM][c];
                }
            }
            first = false;
            ++captures;
        }
        out.set(f.mIndex, {k}, uint64_t(k));
        for (size_t c = 0; c < ch; ++c) {
            out.set(f.mChannel, {k, c}, uint64_t(c + 1));
            out.set(f.mPeakFrequencyHz, {k, c}, static_cast<double>(data->m_converted.m_peak_freq[rp_dsp_api::DBM][c]));
            out.set(f.mPeakDbm, {k, c}, static_cast<double>(data->m_converted.m_peak_power[rp_dsp_api::DBM][c]));
        }
        if (peakLines) {
            printPeaks(t, *data, channels, p.values);
        }
        if (k + 1 < p.count) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));  // as the old tool
        }
    }
    out.debug("measured: " + std::to_string(captures) + " captures");

    const auto& freq = data->m_converted.m_freq_vector;
    const std::vector<uint32_t> idx = inRange(freq, length, p);
    std::vector<std::vector<double>> mean(ch, std::vector<double>(length, 0.0));
    for (size_t c = 0; c < ch; ++c) {
        for (uint32_t i = 0; i < length; ++i) {
            mean[c][i] = sum[c][i] / static_cast<double>(captures);
        }
    }

    // the file
    files::FileList list(out, s.out);
    if (sink) {
        if (target->format != files::Format::Csv) {
            // bin_freq: channel id 0 first, the frequency of every point (Hz), then the inputs
            const bool withFreq = target->format == files::Format::BinFreq;
            bin_lib::FileInfo info;
            info.source = bin_lib::Source::ADC;
            info.clock = facts.adcRateHz;
            info.decimation = p.decimation;
            if (withFreq) {
                bin_lib::ChannelInfo fi;
                fi.id = 0;
                fi.type = bin_lib::SampleType::FLOAT32;
                info.channels.push_back(fi);
            }
            for (int c = 0; c < channels; ++c) {
                bin_lib::ChannelInfo ci;
                ci.id = static_cast<uint8_t>(c + 1);
                ci.type = bin_lib::SampleType::FLOAT32;
                ci.adcBits = facts.adcBits;
                info.channels.push_back(ci);
            }
            files::BinWriter w(*sink, info);
            std::vector<float> values(idx.size());
            const size_t first = withFreq ? 1 : 0;
            if (withFreq) {
                for (size_t j = 0; j < idx.size(); ++j) {
                    values[j] = static_cast<float>(freq[idx[j]]);
                }
                w.append(0, values.data(), values.size());
            }
            for (size_t c = 0; c < ch; ++c) {
                for (size_t j = 0; j < idx.size(); ++j) {
                    values[j] = static_cast<float>(mean[c][idx[j]]);
                }
                w.append(static_cast<uint8_t>(c + first), values.data(), values.size());
            }
        } else {
            std::vector<files::CsvWriter::Column> cols = {{"freq", "Hz"}};
            for (int c = 1; c <= channels; ++c) {
                cols.push_back({"ch" + std::to_string(c), "dBm"});
                if (p.csvLimit) {
                    cols.push_back({"ch" + std::to_string(c) + "_min", "dBm"});
                    cols.push_back({"ch" + std::to_string(c) + "_max", "dBm"});
                }
            }
            files::CsvWriter w(*sink, cols);
            std::vector<double> row(cols.size());
            for (const uint32_t i : idx) {
                rp::cli::checkInterrupted();
                size_t j = 0;
                row[j++] = static_cast<double>(freq[i]);
                for (size_t c = 0; c < ch; ++c) {
                    row[j++] = mean[c][i];
                    if (p.csvLimit) {
                        row[j++] = static_cast<double>(lo[c][i]);
                        row[j++] = static_cast<double>(hi[c][i]);
                    }
                }
                w.row(row.data(), row.size());
            }
            w.flush();
        }
        list.add(sink->commit());
    }

    // the result
    const double rate = static_cast<double>(facts.adcRateHz) / p.decimation;
    out.set(f.window, p.window);
    out.set(f.minHz, static_cast<double>(p.minHz));
    out.set(f.maxHz, static_cast<double>(p.maxHz));
    out.set(f.decimation, uint64_t(p.decimation));
    out.set(f.rateHz, rate);
    out.set(f.resolutionHz, rate / ADC_BUFFER_SIZE);
    out.set(f.firstHz, idx.empty() ? Json() : Json(static_cast<double>(freq[idx.front()])));
    out.set(f.points, uint64_t(idx.size()));
    out.set(f.count, uint64_t(p.count));
    out.set(f.averages, uint64_t(p.averages));
    for (size_t c = 0; c < ch; ++c) {
        out.set(f.channel, {c}, uint64_t(c + 1));
        out.set(f.peakFrequencyHz, {c}, static_cast<double>(peakHz[c]));
        out.set(f.peakDbm, {c}, static_cast<double>(peakDbm[c]));
        out.set(f.peakV, {c}, static_cast<double>(data->m_converted.m_peak_power[rp_dsp_api::VOLT][c]));
        std::vector<double> level;
        for (const uint32_t i : idx) {
            level.push_back(mean[c][i]);
        }
        out.set(f.noiseFloorDbm, {c}, level.empty() ? Json() : Json(median(level)));
    }

    // the text: the lines of the old spectrum, inputs numbered from 1
    if (t != nullptr) {
        if (p.csv && !target) {
            std::fprintf(t, "Frequency (Hz)");
            for (int c = 0; c < channels; ++c) {
                std::fprintf(t, ", ch%d (dB)", c + 1);
            }
            std::fprintf(t, "\n");
            for (const uint32_t i : idx) {
                std::fprintf(t, "%.2f", static_cast<double>(freq[i]));
                for (size_t c = 0; c < ch; ++c) {
                    std::fprintf(t, ", %.2f", mean[c][i]);
                }
                std::fprintf(t, "\n");
            }
        } else if (p.csvLimit && !target) {
            std::fprintf(t, "Frequency (Hz)");
            for (int c = 0; c < channels; ++c) {
                std::fprintf(t, ", ch%d min (dB), ch%d max (dB)", c + 1, c + 1);
            }
            std::fprintf(t, "\n");
            for (const uint32_t i : idx) {
                std::fprintf(t, "%.2f", static_cast<double>(freq[i]));
                for (size_t c = 0; c < ch; ++c) {
                    // min and max (the old spectrum prints the minimum twice)
                    std::fprintf(t, ", %.2f, %.2f", static_cast<double>(lo[c][i]), static_cast<double>(hi[c][i]));
                }
                std::fprintf(t, "\n");
            }
        } else if (!p.values) {
            for (int c = 0; c < channels; ++c) {
                std::fprintf(t, "ch%d peak summary: %.2f Hz, %.2f dB\n", c + 1, static_cast<double>(peakHz[static_cast<size_t>(c)]),
                             static_cast<double>(peakDbm[static_cast<size_t>(c)]));
            }
        }
    }
    return 0;
}

}  // namespace spectool
