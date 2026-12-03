/**
 * @brief The capture of the scope tools (see acq_core.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "acq_core.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "axi_mem.h"
#include "rp-cli/error.h"
#include "rp-cli/rp_codes.h"
#include "rp-cli/wait.h"

namespace rp::scope {

namespace board = rp::cli::board;
using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Json;

namespace {

auto detail(const char* option, Json value = Json()) -> Json {
    Json d = Json::object();
    d["option"] = option;
    if (!value.isNull()) {
        d["value"] = value;
    }
    return d;
}

}  // namespace

auto triggerOf(const std::string& t) -> Trigger {
    if (t == "now") {
        return {RP_TRIG_SRC_NOW, 0};
    }
    const std::string edge = t.substr(t.size() - 2);
    const int e = edge == "pe" ? 0 : edge == "ne" ? 1 : 2;
    if (t.rfind("ext_", 0) == 0) {
        static const rp_acq_trig_src_t ext[3] = {RP_TRIG_SRC_EXT_PE, RP_TRIG_SRC_EXT_NE, RP_TRIG_SRC_EXT_AE};
        return {ext[e], -1};
    }
    if (t.rfind("awg_", 0) == 0) {
        static const rp_acq_trig_src_t awg[3] = {RP_TRIG_SRC_AWG_PE, RP_TRIG_SRC_AWG_NE, RP_TRIG_SRC_AWG_AE};
        return {awg[e], -2};
    }
    const int ch = t[2] - '0';
    static const rp_acq_trig_src_t table[4][3] = {{RP_TRIG_SRC_CHA_PE, RP_TRIG_SRC_CHA_NE, RP_TRIG_SRC_CHA_AE},
                                                  {RP_TRIG_SRC_CHB_PE, RP_TRIG_SRC_CHB_NE, RP_TRIG_SRC_CHB_AE},
                                                  {RP_TRIG_SRC_CHC_PE, RP_TRIG_SRC_CHC_NE, RP_TRIG_SRC_CHC_AE},
                                                  {RP_TRIG_SRC_CHD_PE, RP_TRIG_SRC_CHD_NE, RP_TRIG_SRC_CHD_AE}};
    return {table[ch - 1][e], ch};
}

auto triggerName(rp_acq_trig_src_t s) -> std::string {
    switch (s) {
        case RP_TRIG_SRC_DISABLED:
            return "disabled";
        case RP_TRIG_SRC_NOW:
            return "now";
        case RP_TRIG_SRC_CHA_PE:
            return "ch1_pe";
        case RP_TRIG_SRC_CHA_NE:
            return "ch1_ne";
        case RP_TRIG_SRC_CHA_AE:
            return "ch1_ae";
        case RP_TRIG_SRC_CHB_PE:
            return "ch2_pe";
        case RP_TRIG_SRC_CHB_NE:
            return "ch2_ne";
        case RP_TRIG_SRC_CHB_AE:
            return "ch2_ae";
        case RP_TRIG_SRC_CHC_PE:
            return "ch3_pe";
        case RP_TRIG_SRC_CHC_NE:
            return "ch3_ne";
        case RP_TRIG_SRC_CHC_AE:
            return "ch3_ae";
        case RP_TRIG_SRC_CHD_PE:
            return "ch4_pe";
        case RP_TRIG_SRC_CHD_NE:
            return "ch4_ne";
        case RP_TRIG_SRC_CHD_AE:
            return "ch4_ae";
        case RP_TRIG_SRC_EXT_PE:
            return "ext_pe";
        case RP_TRIG_SRC_EXT_NE:
            return "ext_ne";
        case RP_TRIG_SRC_EXT_AE:
            return "ext_ae";
        case RP_TRIG_SRC_AWG_PE:
            return "awg_pe";
        case RP_TRIG_SRC_AWG_NE:
            return "awg_ne";
        case RP_TRIG_SRC_AWG_AE:
            return "awg_ae";
        default:
            return "unknown (" + std::to_string(static_cast<int>(s)) + ")";
    }
}

// The scale of the calibrated counts of librp: volts = counts * fullScale / 2^(bits-1) * gain + offset
// (acq_GetDataV with cmn_convertToVoltSigned).
auto scaleOf(Hw& api, int ch, int bits) -> std::pair<double, double> {
    float fullScale = 0, gainV = 0, offset = 0;
    RP_CLI_TRY(api.AcqGetGainV(rpChannel(ch), &gainV));
    RP_CLI_TRY(api.AcqGetOffset(rpChannel(ch), &offset));
    RP_CLI_TRY_HP(api.adcFullScaleV(&fullScale));
    return {static_cast<double>(fullScale) / std::ldexp(1.0, bits - 1) * gainV, offset};
}

// The board for the plan (librp initialized, the lock taken): everything up to arming the trigger;
// the cleanup stops it again.
auto setupCapture(Plan& p, const board::Context& ctx, rp::cli::Output& out, Hw& api, const std::function<void(const char*)>& step) -> void {
    const board::BoardFacts& facts = ctx.facts();

    // the ADC chip of the 250-12 is configured over SPI, as by the old tool
    api.configureAdcChip();
    // the calibration first: read from the EEPROM once (0.8 s); the reset of the acquisition
    // below uses it instead of reading it again
    if (api.calibInit() != 0) {
        fail(Exit::Hw, "Cannot read the calibration from the EEPROM (rp_CalibInit)", Json::object(), "Check it with 'calib -r'; --calibration false captures without it.");
    }
    step("the calibration read");
    // every setting of the acquisition to its default (averaging on, filters bypassed, no AXI, ...):
    // what a web application left does not change the capture
    RP_CLI_TRY(api.AcqReset());
    step("the acquisition reset");

    AxiRegion region;
    std::vector<uint32_t> axiAt;  // the buffer of every input
    std::optional<AxiMemLock> axiLock;
    if (p.axi) {
        api.AcqAxiGetMemoryRegion(&region.start, &region.size);
        const uint64_t max = region.size / (2ull * facts.adcChannels) / 8 * 8;
        if (max == 0) {
            fail(Exit::Unsupported, "No DMA buffer for --axi on this board (rp_AcqAxiGetMemoryRegion)", detail("axi"));
        }
        if (p.bufferSamples > max) {
            fail(Exit::Range, "--samples " + std::to_string(p.n) + " is more than the " + std::to_string(max) + " the DMA buffer holds per input",
                 detail("samples", p.n), "Give at most " + std::to_string(max) + " samples.");
        }
        // the buffers go where no output plays from (rp-generate --axi keeps its waveform there after
        // it ended): the FPGA registers say where; the lock is held until the inputs are enabled
        axiLock.emplace(api.root());
        const auto others = axiInUse(api, api.root(), 0, true);
        auto used = others;
        const uint64_t bytes = uint64_t(p.bufferSamples) * 2;
        for (int i = 0; i < facts.adcChannels; ++i) {
            const auto at = axiPlace(region, used, bytes, kAxiAlign, false);
            if (!at) {
                axiNoRoom(bytes * static_cast<uint64_t>(facts.adcChannels), region, others, "samples");
            }
            axiAt.push_back(*at);
            AxiUse mine;
            mine.channel = i + 1;
            mine.start = *at;
            mine.end = static_cast<uint32_t>(*at + bytes);
            used.push_back(mine);
        }
        RP_CLI_TRY(api.AcqResetFpga());
    }
    if (facts.adc16BitMode) {
        RP_CLI_TRY(api.AcqSet16BitMode(p.bits16));
    }
    // once for all inputs, before a split mode: on the 4-Input a write of one input clears the
    // averaging of inputs 3 and 4 in the split mode (scope audit 3.3)
    RP_CLI_TRY(api.AcqSetAveraging(p.averaging));

    // calibration and the FPGA filters, as the old tool (the calibration was read before the reset)
    for (int i = 0; i < facts.adcChannels; ++i) {
        RP_CLI_TRY(api.AcqSetBypassFilter(static_cast<rp_channel_t>(i), p.bypass));
    }
    if (api.applyAcqCalibration(p.calibration, p.equalization, p.shaping) != 0) {
        fail(Exit::Hw, "Cannot apply the calibration (rp_CalibrationSetParams)");
    }
    for (int i = 0; i < facts.adcChannels; ++i) {
        const auto c = static_cast<rp_channel_t>(i);
        if (api.adcCalibInFpga()) {
            RP_CLI_TRY(api.AcqSetCalibInFPGA(c));
        }
        if (facts.adcAcDc) {
            RP_CLI_TRY(api.AcqSetAC_DC(c, p.dc[static_cast<size_t>(i)] ? RP_DC : RP_AC));
        }
        if (facts.adcLvHv) {
            RP_CLI_TRY(api.AcqSetGain(c, p.hv[static_cast<size_t>(i)] ? RP_HIGH : RP_LOW));
        }
    }
    if (p.debounceS) {
        RP_CLI_TRY(api.AcqSetExtTriggerDebouncerUs(*p.debounceS * 1e6));
    }
    if (p.triggerOut) {
        const bool adc = *p.triggerOut == "adc";
        if (adc) {
            RP_CLI_TRY(api.SetSourceTrigOutput(OUT_TR_ADC));
        }
        RP_CLI_TRY(api.SetDpinEnableTrigOutput(adc));
    }

    // the capture
    const uint32_t after = static_cast<uint32_t>(p.n - p.pre);
    if (p.axi) {
        RP_CLI_TRY(api.AcqAxiSetDecimationFactor(static_cast<uint32_t>(p.dec)));
        for (int i = 0; i < facts.adcChannels; ++i) {
            const auto c = static_cast<rp_channel_t>(i);
            RP_CLI_TRY(api.AcqAxiSetTriggerDelay(c, static_cast<int32_t>(after)));
            RP_CLI_TRY(api.AcqAxiSetBufferSamples(c, axiAt[static_cast<size_t>(i)], p.bufferSamples));
            RP_CLI_TRY(api.AcqAxiEnable(c, true));
        }
        axiLock.reset();  // the registers show the buffers now
    }
    if (p.split) {
        // as acquire_p: the split mode, then per input its decimation and delay, in the order 1..4:
        // on the 4-Input a write of input 1 also lands in input 3 (scope audit 3.2)
        RP_CLI_TRY(api.AcqSetSplitTrigger(true));
        for (const auto& c : p.chans) {
            RP_CLI_TRY(api.AcqSetDecimationFactorCh(rpChannel(c.ch), static_cast<uint32_t>(p.dec)));
            RP_CLI_TRY(api.AcqSetTriggerDelayDirectCh(rpChannel(c.ch), after));
        }
        // the level into the comparator of the source (P3: acquire_p wrote the captured input's)
        for (const auto& c : p.chans) {
            if (c.trig.channel > 0) {
                RP_CLI_TRY(api.AcqSetTriggerLevel(static_cast<rp_channel_trigger_t>(c.trig.channel - 1), static_cast<float>(c.level)));
            } else if (c.trig.channel == -1 && board::extTriggerLevel(ctx)) {
                RP_CLI_TRY(api.SetExternalTriggerLevel(static_cast<float>(c.level)));
            }
        }
    } else {
        RP_CLI_TRY(api.AcqSetDecimationFactor(static_cast<uint32_t>(p.dec)));
        RP_CLI_TRY(api.AcqSetTriggerDelayDirect(after));
        if (p.trig.channel > 0) {
            RP_CLI_TRY(api.AcqSetTriggerLevel(static_cast<rp_channel_trigger_t>(p.trig.channel - 1), static_cast<float>(p.level)));
        } else if (p.trig.channel == -1 && board::extTriggerLevel(ctx)) {
            RP_CLI_TRY(api.SetExternalTriggerLevel(static_cast<float>(p.level)));
        }
    }
    if (p.hysteresis) {
        RP_CLI_TRY(api.AcqSetTriggerHyst(static_cast<float>(*p.hysteresis)));
    }

    const int adcChannels = facts.adcChannels;
    const bool axi = p.axi;
    const bool split = p.split;
    out.onCleanup("stop the acquisition", [&api, axi, adcChannels, split] {
        if (split) {
            for (int i = 0; i < adcChannels; ++i) {
                const auto c = static_cast<rp_channel_t>(i);
                api.AcqSetTriggerSrcCh(c, RP_TRIG_SRC_DISABLED);
                api.AcqStopCh(c);
            }
        }
        api.AcqStop();
        if (!split) {
            // rp_AcqStop alone leaves the trigger armed and a later edge would still capture (scope
            // audit 3.1); source 0 is not taken by the FPGA (a zero byte means "no change",
            // rp_trig_src.v): only the reset of the write state machine disarms it
            api.AcqResetFpga();
        }
        if (axi) {
            for (int i = 0; i < adcChannels; ++i) {
                api.AcqAxiEnable(static_cast<rp_channel_t>(i), false);
            }
        }
        if (split) {
            // the last write: the old acquire does not touch the split mode, and with it left on its
            // input 2 runs with its own decimation and delay (as after the stock acquire_p, which
            // never turns it off). librp (a2830be11) also resets the write state machines here, so
            // that the mode goes off for an input still waiting for its trigger.
            api.AcqSetSplitTrigger(false);
        }
    });
    step("set up");
}

auto shoot(Plan& p, Hw& api, rp::cli::Output& out, bool first, const std::function<void()>& armed) -> Shot {
    Shot shot;
    const auto deadline = rp::cli::Deadline::after(p.timeout);
    const auto t0 = std::chrono::steady_clock::now();
    const auto trigCh = static_cast<rp_channel_t>(p.trig.channel > 0 ? p.trig.channel - 1 : 0);
    const auto waitInt = [&](const std::function<int(int)>& read, const std::string& name) {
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
    if (p.split) {
        for (const auto& c : p.chans) {
            RP_CLI_TRY(api.AcqStartCh(rpChannel(c.ch)));
        }
        if (p.pre > 0) {
            for (const auto& c : p.chans) {
                rp::cli::waitUntil(
                    [&] {
                        uint32_t count = 0;
                        api.AcqGetPreTriggerCounterCh(rpChannel(c.ch), &count);
                        return count >= p.pre;
                    },
                    deadline, "the samples before the trigger of input " + std::to_string(c.ch));
            }
        }
        for (const auto& c : p.chans) {
            RP_CLI_TRY(api.AcqSetTriggerSrcCh(rpChannel(c.ch), c.trig.source));
        }
        if (armed) {
            armed();
        }
        for (auto& c : p.chans) {
            const auto ch = rpChannel(c.ch);
            char w[112];
            std::snprintf(w, sizeof(w), "the trigger of input %d (%s at %g V)", c.ch, c.trigName.c_str(), c.level);
            const std::string fillName = "the end of the capture of input " + std::to_string(c.ch);
            if (p.interrupts) {
                waitInt([&api, ch](int ms) { return api.AcqIntTriggerReadCh(ch, ms); }, w);
                waitInt([&api, ch](int ms) { return api.AcqIntFillReadCh(ch, ms); }, fillName);
            } else {
                rp::cli::waitUntil(
                    [&api, ch] {
                        rp_acq_trig_state_t st = RP_TRIG_STATE_WAITING;
                        api.AcqGetTriggerStateCh(ch, &st);
                        return st == RP_TRIG_STATE_TRIGGERED;
                    },
                    deadline, w);
                rp::cli::waitUntil(
                    [&api, ch] {
                        bool full = false;
                        api.AcqGetBufferFillStateCh(ch, &full);
                        return full;
                    },
                    deadline, fillName);
            }
            RP_CLI_TRY(api.AcqStopCh(ch));
            c.waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            RP_CLI_TRY(api.AcqGetWritePointerAtTrigCh(ch, &c.pos));
            c.pos = static_cast<uint32_t>((c.pos + board::kAdcBufferSamples - p.pre) % board::kAdcBufferSamples);
            uint64_t ns = 0;
            if (api.AcqGetTimestamp(ch, &ns) == RP_OK) {
                c.triggerNs = ns;
            }
        }
    } else {
        RP_CLI_TRY(api.AcqStart());
        if (p.pre > 0) {
            // the samples before the trigger must be in the buffer before the trigger is armed
            rp::cli::waitUntil(
                [&] {
                    uint32_t count = 0;
                    api.AcqGetPreTriggerCounter(&count);
                    return count >= p.pre;
                },
                deadline, "the samples before the trigger");
        }
        RP_CLI_TRY(api.AcqSetTriggerSrc(p.trig.source));
        if (armed) {
            armed();  // e.g. start the stimulus that triggers the capture
        }
        char what[96];
        if (p.trig.hasLevel()) {
            std::snprintf(what, sizeof(what), "the trigger (%s at %g V)", p.trigName.c_str(), p.level);
        } else {
            std::snprintf(what, sizeof(what), "the trigger (%s)", p.trigName.c_str());
        }
        if (p.interrupts) {
            waitInt([&api](int ms) { return api.AcqIntTriggerRead(ms); }, what);
            waitInt([&api](int ms) { return api.AcqIntFillRead(ms); }, "the end of the capture");
        } else {
            rp::cli::waitUntil(
                [&] {
                    rp_acq_trig_state_t s = RP_TRIG_STATE_WAITING;
                    api.AcqGetTriggerState(&s);
                    return s == RP_TRIG_STATE_TRIGGERED;
                },
                deadline, what);
            rp::cli::waitUntil(
                [&] {
                    bool full = false;
                    if (p.axi) {
                        api.AcqAxiGetBufferFillState(trigCh, &full);
                    } else {
                        api.AcqGetBufferFillState(&full);
                    }
                    return full;
                },
                deadline, "the end of the capture");
        }
        RP_CLI_TRY(api.AcqStop());
        uint64_t ns = 0;
        if (api.AcqGetTimestamp(trigCh, &ns) == RP_OK) {
            shot.triggerNs = ns;
        }
    }
    shot.waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    // the samples: once, as calibrated counts; volts by their scale
    uint32_t commonPos = 0;
    if (!p.split) {
        if (p.axi) {
            RP_CLI_TRY(api.AcqAxiGetWritePointerAtTrig(trigCh, &commonPos));
            // the position in the buffer of the input (bufferSamples, not 16384: A9)
            commonPos = static_cast<uint32_t>((uint64_t(commonPos) + p.bufferSamples - p.pre % p.bufferSamples) % p.bufferSamples);
        } else {
            RP_CLI_TRY(api.AcqGetWritePointerAtTrig(&commonPos));
            commonPos = static_cast<uint32_t>((commonPos + board::kAdcBufferSamples - p.pre) % board::kAdcBufferSamples);
        }
    }
    for (auto& c : p.chans) {
        if (!p.split) {
            c.pos = commonPos;
        }
        const uint32_t pos = c.pos;
        c.counts.assign(p.n, 0);
        uint32_t size = static_cast<uint32_t>(p.n);
        if (p.axi) {
            RP_CLI_TRY(api.AcqAxiGetDataRaw(rpChannel(c.ch), pos, &size, c.counts.data()));
        } else if (p.calibration) {
            RP_CLI_TRY(api.AcqGetDataRawWithCalib(rpChannel(c.ch), pos, &size, c.counts.data()));
        } else {
            RP_CLI_TRY(api.AcqGetDataRaw(rpChannel(c.ch), pos, &size, c.counts.data()));
        }
        if (!first) {
            continue;  // the scale is the same for every capture of a series
        }
        std::tie(c.scale, c.offset) = scaleOf(api, c.ch, p.bits);
        // the scale against the volts of librp on the first samples: a mismatch is fitted
        const uint32_t m = static_cast<uint32_t>(std::min<uint64_t>(p.n, 4096));
        std::vector<float> volts(m);
        uint32_t vsize = m;
        if (p.axi) {
            RP_CLI_TRY(api.AcqAxiGetDataV(rpChannel(c.ch), pos, &vsize, volts.data()));
        } else {
            RP_CLI_TRY(api.AcqGetDataV(rpChannel(c.ch), pos, &vsize, volts.data()));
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
    return shot;
}

auto binInfo(const Plan& p, const board::BoardFacts& facts) -> bin_lib::FileInfo {
    bin_lib::FileInfo info;
    info.source = bin_lib::Source::ADC;
    info.clock = facts.adcRateHz;
    info.decimation = static_cast<uint32_t>(p.dec);
    info.startTime = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    info.flags = (p.split || p.trig.channel != 0) ? bin_lib::FILE_FLAG_TRIGGER_MODE : 0;
    for (const auto& c : p.chans) {
        bin_lib::ChannelInfo ci;
        ci.id = static_cast<uint8_t>(c.ch);
        ci.type = bin_lib::SampleType::INT16;
        ci.flags = static_cast<uint16_t>(bin_lib::CHANNEL_FLAG_SCALE | (p.calibration ? bin_lib::CHANNEL_FLAG_CALIBRATED : 0));
        ci.adcBits = static_cast<uint8_t>(p.bits);
        ci.gain = facts.adcLvHv ? (c.hv ? bin_lib::InputGain::HV : bin_lib::InputGain::LV) : bin_lib::InputGain::UNKNOWN;
        ci.voltsPerCount = static_cast<float>(c.scale);
        ci.offsetV = static_cast<float>(c.offset);
        info.channels.push_back(ci);
    }
    return info;
}

auto stepper(rp::cli::Output& out) -> std::function<void(const char*)> {
    const auto start = std::chrono::steady_clock::now();
    return [&out, start](const char* what) {
        char m[96];
        std::snprintf(m, sizeof(m), "%7.1f ms  %s", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), what);
        out.debug(m);
    };
}

}  // namespace rp::scope
