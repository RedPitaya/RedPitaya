/**
 * @brief Fake librp and /dev/mem for the unit tests of monitor.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "librp_fake.h"

#include <cerrno>
#include <cstdio>
#include <cstring>

#include "rp.h"
#include "rp_hw.h"

namespace fakerp {

auto state() -> State& {
    static State s;
    return s;
}

auto reset() -> void {
    state() = State{};
}

auto FakeMem::open() -> int {
    if (failOpen) {
        errno = EACCES;
        return -1;
    }
    ++opens;  // the descriptors handed out
    return 42;
}

auto FakeMem::map(int, uint32_t base, size_t size) -> void* {
    ++maps;
    mappedBases.push_back(base);
    if (failMap) {
        errno = EINVAL;
        return reinterpret_cast<void*>(-1);
    }
    Mapping m{base, size, std::vector<uint32_t>(size / 4)};
    for (size_t i = 0; i < m.buffer.size(); ++i) {
        const auto it = words.find(base + static_cast<uint32_t>(4 * i));
        m.buffer[i] = it == words.end() ? 0 : it->second;
    }
    m_maps.push_back(std::move(m));
    return m_maps.back().buffer.data();
}

auto FakeMem::unmap(void* addr, size_t) -> int {
    ++unmaps;
    for (auto it = m_maps.begin(); it != m_maps.end(); ++it) {
        if (it->buffer.data() == addr) {
            for (size_t i = 0; i < it->buffer.size(); ++i) {
                const uint32_t a = it->base + static_cast<uint32_t>(4 * i);
                if (it->buffer[i] != 0 || words.count(a) > 0) {
                    words[a] = it->buffer[i];
                }
            }
            m_maps.erase(it);
            return 0;
        }
    }
    errno = EINVAL;
    return -1;
}

auto FakeMem::close(int) -> void {
    ++closes;
}

}  // namespace fakerp

namespace {

auto fails(const std::string& name) -> bool {
    fakerp::state().calls.push_back(name);
    return fakerp::state().failing.count(name) > 0;
}

auto power(const char* name, uint32_t* raw, float* value, uint32_t r, float v) -> int {
    if (fails(name)) {
        return RP_EOMD;
    }
    *raw = r;
    *value = v;
    return RP_OK;
}

}  // namespace

int rp_InitReset(bool) {
    fakerp::state().calls.push_back("rp_InitReset");
    ++fakerp::state().inits;
    return fakerp::state().initError;
}

int rp_Release() {
    fakerp::state().calls.push_back("rp_Release");
    ++fakerp::state().releases;
    return RP_OK;
}

float rp_GetCPUTemperature(uint32_t* raw) {
    fakerp::state().calls.push_back("rp_GetCPUTemperature");
    *raw = 0x9a3;
    return 51.25f;
}

int rp_ApinGetValue(rp_apin_t pin, float* value, uint32_t* raw) {
    static const char* names[] = {"AOUT0", "AOUT1", "AOUT2", "AOUT3", "AIN0", "AIN1", "AIN2", "AIN3"};
    const int p = static_cast<int>(pin);
    if (p < 0 || p > 7) {
        return RP_EPN;
    }
    if (fails(names[p])) {
        return RP_EOMD;
    }
    *value = fakerp::state().apin[p];
    *raw = static_cast<uint32_t>(fakerp::state().apin[p] * 1000);
    return RP_OK;
}

int rp_GetPowerI4(uint32_t* raw, float* value) {
    return power("rp_GetPowerI4", raw, value, 0xc80, 5.01f);
}
int rp_GetPowerVCCPINT(uint32_t* raw, float* value) {
    return power("rp_GetPowerVCCPINT", raw, value, 0x555, 1.0f);
}
int rp_GetPowerVCCPAUX(uint32_t* raw, float* value) {
    return power("rp_GetPowerVCCPAUX", raw, value, 0x999, 1.8f);
}
int rp_GetPowerVCCBRAM(uint32_t* raw, float* value) {
    return power("rp_GetPowerVCCBRAM", raw, value, 0x556, 1.001f);
}
int rp_GetPowerVCCINT(uint32_t* raw, float* value) {
    return power("rp_GetPowerVCCINT", raw, value, 0x554, 0.999f);
}
int rp_GetPowerVCCAUX(uint32_t* raw, float* value) {
    return power("rp_GetPowerVCCAUX", raw, value, 0x998, 1.799f);
}
int rp_GetPowerVCCDDR(uint32_t* raw, float* value) {
    return power("rp_GetPowerVCCDDR", raw, value, 0x800, 1.5f);
}

int rp_AOpinSetValue(unsigned int pin, float value) {
    if (fails("rp_AOpinSetValue")) {
        return RP_EOMD;
    }
    fakerp::state().aoutSet.emplace_back(pin, value);
    return RP_OK;
}

int rp_GetFreqCounter(uint32_t* value) {
    if (fails("rp_GetFreqCounter")) {
        return RP_EOMD;
    }
    *value = fakerp::state().freq;
    return RP_OK;
}

int rp_AcqAxiGetMemoryRegion(uint32_t* start, uint32_t* size) {
    if (fails("rp_AcqAxiGetMemoryRegion")) {
        return RP_EOMD;
    }
    *start = fakerp::state().axiStart;
    *size = fakerp::state().axiSize;
    return RP_OK;
}

// the register printers of librp: a marker line each
#define FAKE_PRINTER(name)            \
    int name() {                      \
        std::printf("%s\n", #name);   \
        return RP_OK;                 \
    }
FAKE_PRINTER(rp_PrintHouseRegset)
FAKE_PRINTER(rp_PrintOscRegset)
FAKE_PRINTER(rp_PrintAsgRegset)
FAKE_PRINTER(rp_PrintAmsRegset)
FAKE_PRINTER(rp_PrintDaisyRegset)

int rp_PrintAsgChannelData(rp_channel_t channel) {
    std::printf("rp_PrintAsgChannelData %d\n", static_cast<int>(channel));
    return RP_OK;
}
