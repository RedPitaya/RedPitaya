/**
 * @brief LaHw on librp-la.
 *
 * The capture goes through the C API: CLAController runs it in a thread without a timeout and fires
 * a software trigger 1 s after a start without triggers. The controller is made only to decode,
 * and the SIGINT handler its constructor sets (std::signal, it fires rp_Stop) is replaced by the
 * one rp-cli had: the first signal must reach the cooperative stop of the tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <signal.h>

#include <mutex>

#include "la/rp_la.h"
#include "la/rp_la_api.h"
#include "la_hw.h"

namespace latool {

namespace {

class LibLaHw final : public LaHw {
   public:
    auto open() -> int override { return rp_la::rp_OpenUnit(); }
    auto close() -> int override { return rp_la::rp_CloseUnit(); }
    auto enableRle(bool enable) -> int override { return rp_la::rp_EnableDigitalPortDataRLE(enable); }
    auto setPolarity(uint32_t mask) -> int override { return rp_la::rp_SetPolarity(mask); }
    auto setTriggers(const std::array<Edge, kLines>& lines) -> int override {
        rp_la::RP_DIGITAL_CHANNEL_DIRECTIONS d[rp_la::RP_MAX_DIGITAL_CHANNELS];
        for (int i = 0; i < rp_la::RP_MAX_DIGITAL_CHANNELS; ++i) {
            d[i].channel = static_cast<rp_la::RP_DIGITAL_CHANNEL>(i);
            d[i].direction = i < kLines ? static_cast<rp_la::RP_DIGITAL_DIRECTION>(lines[i]) : rp_la::RP_DIGITAL_DONT_CARE;
        }
        return rp_la::rp_SetTriggerDigitalPortProperties(d, rp_la::RP_MAX_DIGITAL_CHANNELS);
    }
    auto run(uint32_t pre, uint32_t post, uint32_t decimation) -> int override {
        double ms = 0;
        return rp_la::rp_Run(pre, post, decimation, &ms);
    }
    auto waitData() -> int override { return rp_la::rp_WaitDataRLE(0); }
    auto softwareTrigger() -> int override { return rp_la::rp_SoftwareTrigger(); }
    auto capturedWords(uint32_t& words) -> int override { return rp_la::rp_GetCapturedBlocksRLE(&words); }
    auto readWords(uint8_t* buffer, size_t bytes, uint32_t& words, uint64_t& samples) -> int override {
        rp_la::rp_SetDataBuffer(reinterpret_cast<int16_t*>(buffer), bytes);
        samples = 0;
        return rp_la::rp_GetValuesRLE(&words, &samples);
    }
    auto ringBytes() -> uint64_t override { return controller().getReservedMemorySize(); }
    auto usableMemory() -> uint64_t override { return controller().getUsableMemory(); }
    auto decode(const DecoderSpec& spec, const uint8_t* words, size_t bytes) -> std::vector<Packet> override {
        const auto items = controller().decodeNP(static_cast<rp_la::la_Decoder_t>(spec.type), spec.libJson, const_cast<uint8_t*>(words), static_cast<int>(bytes));
        std::vector<Packet> packets;
        packets.reserve(items.size());
        for (const auto& p : items) {
            packets.push_back(Packet{p.line_name, p.control, p.data, p.bitsInPack, p.sampleStart, p.length});
        }
        return packets;
    }
    auto annotation(DecoderType type, uint8_t control) -> std::string override {
        return controller().getAnnotation(static_cast<rp_la::la_Decoder_t>(type), control);
    }

   private:
    auto controller() -> rp_la::CLAController& {
        std::call_once(m_once, [this] {
            struct sigaction saved {};
            ::sigaction(SIGINT, nullptr, &saved);
            m_controller = std::make_unique<rp_la::CLAController>();
            ::sigaction(SIGINT, &saved, nullptr);
        });
        return *m_controller;
    }
    std::once_flag m_once;
    std::unique_ptr<rp_la::CLAController> m_controller;
};

}  // namespace

auto boardLa() -> LaHw& {
    static LibLaHw hw;
    return hw;
}

}  // namespace latool
