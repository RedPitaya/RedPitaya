/**
 * @brief Hw for the unit tests on the build host: every call is recorded as "Name(arg, ...)"
 * (a pointer as "*"); FakeHw answers like a board where a trigger comes at once.
 *
 *   FakeHw hw;
 *   hw.signal = [](int ch, uint32_t i) { return int16_t(1000 * std::sin(i * 0.01)); };
 *   hw.failures["GenOffset"] = RP_EOOR;   // the next GenOffset fails
 *   ... run the body ...
 *   EXPECT_LT(hw.index("GenAmp(0"), hw.index("GenOffset(0"));
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_SCOPE_HW_FAKE_H
#define RP_SCOPE_HW_FAKE_H

#include <cstdint>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

#include "hw.h"

namespace rp::scope {

template <typename T>
auto arg(T v) -> std::string {
    std::ostringstream s;
    if constexpr (std::is_enum_v<T> || std::is_same_v<T, bool>) {
        s << static_cast<long long>(v);
    } else {
        s << v;
    }
    return s.str();
}

class FakeHwBase : public Hw {
   public:
#include "hw_override_gen.inc"

    auto init(bool debugRegisters) -> int override { return record("init(" + arg(debugRegisters) + ")"); }
    auto release() -> void override { record("release()"); }
    auto calibInit() -> int override { return record("calibInit()"); }
    auto applyGenCalibration(bool useBoard) -> int override { return record("applyGenCalibration(" + arg(useBoard) + ")"); }
    auto applyAcqCalibration(bool useBoard, bool eq, bool shaping) -> int override {
        return record("applyAcqCalibration(" + arg(useBoard) + ", " + arg(eq) + ", " + arg(shaping) + ")");
    }
    auto arbNames() -> std::vector<std::string> override {
        record("arbNames()");
        return arb.empty() ? std::vector<std::string>{} : std::vector<std::string>{"fake_arb"};
    }
    auto arbSignal(const std::string& name, std::vector<float>& out) -> int override {
        out = arb;
        return record("arbSignal(" + name + ")");
    }
    auto configureAdcChip() -> void override { record("configureAdcChip()"); }
    auto adcFullScaleV(float* value) -> int override {
        *value = 1.0f;
        return record("adcFullScaleV(*)");
    }
    auto adcFilterPresent() -> bool override { return false; }
    auto adcCalibInFpga() -> bool override { return false; }

    std::vector<std::string> calls;
    // a method name -> the code it returns (once: removed when used)
    std::map<std::string, int> failures;
    std::vector<float> arb;  // the ARB signal "fake_arb" (empty: none)

    // Index of the first call that starts with `prefix`; -1 if none
    auto index(const std::string& prefix) const -> long;
    auto count(const std::string& prefix) const -> size_t;

   protected:
    auto record(const std::string& call) -> int;
};

// A board on which every trigger comes at once and the buffer is full; the samples of the inputs
// come from `signal` (counts; volts = counts / 8192), the outputs remember what was set.
class FakeHw : public FakeHwBase {
   public:
    // a free board as a directory tree under the temporary directory (v0.94 loaded, no web
    // application, no servers, no lease); removed by the destructor
    FakeHw();
    ~FakeHw() override;
    FakeHw(const FakeHw&) = delete;
    auto operator=(const FakeHw&) -> FakeHw& = delete;
    auto root() const -> std::string override { return m_root; }
    // a file of the tree, e.g. write("tmp/loaded_fpga.inf", "logic")
    auto write(const std::string& relative, const std::string& text) const -> void;

    std::function<int16_t(int channel, uint32_t index)> signal = [](int, uint32_t) { return int16_t(0); };
    std::map<int, bool> enabled;          // output -> on
    std::map<int, rp_trig_src_t> source;  // output -> trigger source
    uint32_t writePointer = 0;
    bool triggers = true;  // false: a trigger never comes (the state stays WAITING)
    // the FPGA clock at a trigger: every AcqGetTimestamp gives the next one
    uint64_t timestampNs = 1000000000;
    uint64_t timestampStepNs = 1000000;

    // the AXI registers: what the tools set (they persist between runs on one FakeHw) and what
    // another program set (axiOther); AxiGetUsedRanges() answers from them
    struct AxiBuffer {
        uint32_t start = 0, end = 0;
        bool enabled = false;
    };
    std::map<int, AxiBuffer> axiGen, axiAcq;  // 0-based channel
    std::vector<rp_axi_range_t> axiOther;
    static constexpr uint32_t kAxiStart = 0x1000000;
    static constexpr uint32_t kAxiSize = 64u << 20;

    auto AcqGetTriggerState(rp_acq_trig_state_t* state) -> int override;
    auto AcqGetTimestamp(rp_channel_t channel, uint64_t* timeNs) -> int override;
    auto AcqGetTriggerStateCh(rp_channel_t channel, rp_acq_trig_state_t* state) -> int override;
    auto AcqGetBufferFillState(bool* state) -> int override;
    auto AcqGetBufferFillStateCh(rp_channel_t channel, bool* state) -> int override;
    auto AcqAxiGetBufferFillState(rp_channel_t channel, bool* state) -> int override;
    auto AcqGetPreTriggerCounter(uint32_t* value) -> int override;
    auto AcqGetPreTriggerCounterCh(rp_channel_t channel, uint32_t* value) -> int override;
    auto AcqGetWritePointerAtTrig(uint32_t* pos) -> int override;
    auto AcqGetWritePointerAtTrigCh(rp_channel_t channel, uint32_t* pos) -> int override;
    auto AcqAxiGetWritePointerAtTrig(rp_channel_t channel, uint32_t* pos) -> int override;
    auto AcqAxiGetMemoryRegion(uint32_t* start, uint32_t* size) -> int override;
    auto AcqGetGainV(rp_channel_t channel, float* voltage) -> int override;
    auto AcqGetOffset(rp_channel_t channel, float* value) -> int override;
    auto AcqGetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) -> int override;
    auto AcqGetDataRawWithCalib(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) -> int override;
    auto AcqGetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) -> int override;
    auto AcqAxiGetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) -> int override;
    auto AcqAxiGetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) -> int override;
    auto GenOutEnable(rp_channel_t channel) -> int override;
    auto GenOutDisable(rp_channel_t channel) -> int override;
    auto GenOutIsEnabled(rp_channel_t channel, bool* value) -> int override;
    auto GenOutEnableSync(bool enable) -> int override;
    auto GenAxiGetMemoryRegion(uint32_t* start, uint32_t* size) -> int override;
    auto GenAxiReserveMemory(rp_channel_t channel, uint32_t start, uint32_t end) -> int override;
    auto GenAxiSetEnable(rp_channel_t channel, bool state) -> int override;
    auto AcqAxiSetBufferSamples(rp_channel_t channel, uint32_t address, uint32_t samples) -> int override;
    auto AcqAxiEnable(rp_channel_t channel, bool enable) -> int override;
    auto AxiGetUsedRanges(rp_axi_range_t* ranges, uint32_t* count) -> int override;
    auto GenTriggerSource(rp_channel_t channel, rp_trig_src_t src) -> int override;
    auto GenGetTriggerSource(rp_channel_t channel, rp_trig_src_t* src) -> int override;

   private:
    std::string m_root;
};

}  // namespace rp::scope

#endif  // RP_SCOPE_HW_FAKE_H
