/**
 * @brief Hw for the unit tests (see hw_fake.h).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "hw_fake.h"

#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <fstream>

namespace rp::scope {

auto FakeHwBase::record(const std::string& call) -> int {
    calls.push_back(call);
    const std::string name = call.substr(0, call.find('('));
    const auto it = failures.find(name);
    if (it == failures.end()) {
        return 0;
    }
    const int code = it->second;
    failures.erase(it);
    return code;
}

auto FakeHwBase::index(const std::string& prefix) const -> long {
    for (size_t i = 0; i < calls.size(); ++i) {
        if (calls[i].rfind(prefix, 0) == 0) {
            return static_cast<long>(i);
        }
    }
    return -1;
}

auto FakeHwBase::count(const std::string& prefix) const -> size_t {
    size_t n = 0;
    for (const auto& c : calls) {
        n += c.rfind(prefix, 0) == 0 ? 1 : 0;
    }
    return n;
}

#include "hw_fake_gen.inc"

namespace {

auto fill(const FakeHw& hw, rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) -> void {
    for (uint32_t i = 0; i < *size; ++i) {
        buffer[i] = hw.signal(static_cast<int>(channel) + 1, pos + i);
    }
}

auto fillV(const FakeHw& hw, rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) -> void {
    for (uint32_t i = 0; i < *size; ++i) {
        buffer[i] = static_cast<float>(hw.signal(static_cast<int>(channel) + 1, pos + i)) / 8192.0f;
    }
}

}  // namespace

FakeHw::FakeHw() {
    static std::atomic<int> count{0};
    m_root = (std::filesystem::temp_directory_path() / ("rp_scope_fake_" + std::to_string(::getpid()) + "_" + std::to_string(++count))).string();
    std::filesystem::remove_all(m_root);
    const std::string header = "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n";
    write("tmp/loaded_fpga.inf", "v0.94");
    write("configfs/device-tree/overlays/Full/status", "applied\n");
    write("opt/redpitaya/fpga/z10_125/v0.94/fpga.bin", "");
    write("proc/net/tcp", header);
    write("proc/net/tcp6", header);
    write("proc/locks", "");
    std::filesystem::create_directories(std::filesystem::path(m_root) / "run/redpitaya");
}

FakeHw::~FakeHw() {
    std::error_code ec;
    std::filesystem::remove_all(m_root, ec);
}

auto FakeHw::write(const std::string& relative, const std::string& text) const -> void {
    const auto p = std::filesystem::path(m_root) / relative;
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

auto FakeHw::AcqGetTriggerState(rp_acq_trig_state_t* state) -> int {
    *state = triggers ? RP_TRIG_STATE_TRIGGERED : RP_TRIG_STATE_WAITING;
    return FakeHwBase::AcqGetTriggerState(state);
}

auto FakeHw::AcqGetTimestamp(rp_channel_t channel, uint64_t* timeNs) -> int {
    *timeNs = timestampNs;
    timestampNs += timestampStepNs;
    return FakeHwBase::AcqGetTimestamp(channel, timeNs);
}

auto FakeHw::AcqGetTriggerStateCh(rp_channel_t channel, rp_acq_trig_state_t* state) -> int {
    *state = triggers ? RP_TRIG_STATE_TRIGGERED : RP_TRIG_STATE_WAITING;
    return FakeHwBase::AcqGetTriggerStateCh(channel, state);
}

auto FakeHw::AcqGetBufferFillState(bool* state) -> int {
    *state = true;
    return FakeHwBase::AcqGetBufferFillState(state);
}

auto FakeHw::AcqGetBufferFillStateCh(rp_channel_t channel, bool* state) -> int {
    *state = true;
    return FakeHwBase::AcqGetBufferFillStateCh(channel, state);
}

auto FakeHw::AcqAxiGetBufferFillState(rp_channel_t channel, bool* state) -> int {
    *state = true;
    return FakeHwBase::AcqAxiGetBufferFillState(channel, state);
}

auto FakeHw::AcqGetPreTriggerCounter(uint32_t* value) -> int {
    *value = 0xFFFFFFFFu;
    return FakeHwBase::AcqGetPreTriggerCounter(value);
}

auto FakeHw::AcqGetPreTriggerCounterCh(rp_channel_t channel, uint32_t* value) -> int {
    *value = 0xFFFFFFFFu;
    return FakeHwBase::AcqGetPreTriggerCounterCh(channel, value);
}

auto FakeHw::AcqGetWritePointerAtTrig(uint32_t* pos) -> int {
    *pos = writePointer;
    return FakeHwBase::AcqGetWritePointerAtTrig(pos);
}

auto FakeHw::AcqGetWritePointerAtTrigCh(rp_channel_t channel, uint32_t* pos) -> int {
    *pos = writePointer;
    return FakeHwBase::AcqGetWritePointerAtTrigCh(channel, pos);
}

auto FakeHw::AcqAxiGetWritePointerAtTrig(rp_channel_t channel, uint32_t* pos) -> int {
    *pos = writePointer;
    return FakeHwBase::AcqAxiGetWritePointerAtTrig(channel, pos);
}

auto FakeHw::AcqAxiGetMemoryRegion(uint32_t* start, uint32_t* size) -> int {
    *start = kAxiStart;
    *size = kAxiSize;
    return FakeHwBase::AcqAxiGetMemoryRegion(start, size);
}

auto FakeHw::AcqGetGainV(rp_channel_t channel, float* voltage) -> int {
    *voltage = 1.0f;
    return FakeHwBase::AcqGetGainV(channel, voltage);
}

auto FakeHw::AcqGetOffset(rp_channel_t channel, float* value) -> int {
    *value = 0.0f;
    return FakeHwBase::AcqGetOffset(channel, value);
}

auto FakeHw::AcqGetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) -> int {
    fill(*this, channel, pos, size, buffer);
    return FakeHwBase::AcqGetDataRaw(channel, pos, size, buffer);
}

auto FakeHw::AcqGetDataRawWithCalib(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) -> int {
    fill(*this, channel, pos, size, buffer);
    return FakeHwBase::AcqGetDataRawWithCalib(channel, pos, size, buffer);
}

auto FakeHw::AcqGetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) -> int {
    fillV(*this, channel, pos, size, buffer);
    return FakeHwBase::AcqGetDataV(channel, pos, size, buffer);
}

auto FakeHw::AcqAxiGetDataRaw(rp_channel_t channel, uint32_t pos, uint32_t* size, int16_t* buffer) -> int {
    fill(*this, channel, pos, size, buffer);
    return FakeHwBase::AcqAxiGetDataRaw(channel, pos, size, buffer);
}

auto FakeHw::AcqAxiGetDataV(rp_channel_t channel, uint32_t pos, uint32_t* size, float* buffer) -> int {
    fillV(*this, channel, pos, size, buffer);
    return FakeHwBase::AcqAxiGetDataV(channel, pos, size, buffer);
}

auto FakeHw::GenOutEnable(rp_channel_t channel) -> int {
    enabled[static_cast<int>(channel) + 1] = true;
    return FakeHwBase::GenOutEnable(channel);
}

auto FakeHw::GenOutDisable(rp_channel_t channel) -> int {
    enabled[static_cast<int>(channel) + 1] = false;
    return FakeHwBase::GenOutDisable(channel);
}

auto FakeHw::GenOutIsEnabled(rp_channel_t channel, bool* value) -> int {
    *value = enabled[static_cast<int>(channel) + 1];
    return FakeHwBase::GenOutIsEnabled(channel, value);
}

auto FakeHw::GenOutEnableSync(bool enable) -> int {
    enabled[1] = enable;
    enabled[2] = enable;
    return FakeHwBase::GenOutEnableSync(enable);
}

auto FakeHw::GenAxiGetMemoryRegion(uint32_t* start, uint32_t* size) -> int {
    *start = kAxiStart;
    *size = kAxiSize;
    return FakeHwBase::GenAxiGetMemoryRegion(start, size);
}

auto FakeHw::GenAxiReserveMemory(rp_channel_t channel, uint32_t start, uint32_t end) -> int {
    const int rc = FakeHwBase::GenAxiReserveMemory(channel, start, end);
    if (rc == 0) {
        axiGen[static_cast<int>(channel)].start = start;
        axiGen[static_cast<int>(channel)].end = end;
    }
    return rc;
}

auto FakeHw::GenAxiSetEnable(rp_channel_t channel, bool state) -> int {
    axiGen[static_cast<int>(channel)].enabled = state;
    return FakeHwBase::GenAxiSetEnable(channel, state);
}

auto FakeHw::AcqAxiSetBufferSamples(rp_channel_t channel, uint32_t address, uint32_t samples) -> int {
    axiAcq[static_cast<int>(channel)].start = address;
    axiAcq[static_cast<int>(channel)].end = address + samples * 2;
    return FakeHwBase::AcqAxiSetBufferSamples(channel, address, samples);
}

auto FakeHw::AcqAxiEnable(rp_channel_t channel, bool enable) -> int {
    axiAcq[static_cast<int>(channel)].enabled = enable;
    return FakeHwBase::AcqAxiEnable(channel, enable);
}

auto FakeHw::AxiGetUsedRanges(rp_axi_range_t* ranges, uint32_t* count) -> int {
    std::vector<rp_axi_range_t> used = axiOther;
    for (const auto& [ch, b] : axiAcq) {
        if (b.enabled) {
            used.push_back({RP_AXI_USER_ACQ, static_cast<rp_channel_t>(ch), b.start, b.end});
        }
    }
    for (const auto& [ch, b] : axiGen) {
        if (b.enabled) {
            used.push_back({RP_AXI_USER_GEN, static_cast<rp_channel_t>(ch), b.start, b.end});
        }
    }
    const uint32_t room = *count;
    for (uint32_t i = 0; i < used.size() && i < room; ++i) {
        ranges[i] = used[i];
    }
    *count = static_cast<uint32_t>(used.size());
    const int rc = FakeHwBase::AxiGetUsedRanges(ranges, count);
    return rc != 0 ? rc : (used.size() > room ? RP_EOOR : 0);
}

auto FakeHw::GenTriggerSource(rp_channel_t channel, rp_trig_src_t src) -> int {
    source[static_cast<int>(channel) + 1] = src;
    return FakeHwBase::GenTriggerSource(channel, src);
}

auto FakeHw::GenGetTriggerSource(rp_channel_t channel, rp_trig_src_t* src) -> int {
    const auto it = source.find(static_cast<int>(channel) + 1);
    *src = it == source.end() ? RP_GEN_TRIG_SRC_INTERNAL : it->second;
    return FakeHwBase::GenGetTriggerSource(channel, src);
}

}  // namespace rp::scope
