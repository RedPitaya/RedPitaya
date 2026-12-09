/**
 * @brief Fake librp (the calls of monitor) and fake /dev/mem for the unit tests on the build host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef MONITOR_LIBRP_FAKE_H
#define MONITOR_LIBRP_FAKE_H

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "devmem.h"

namespace fakerp {

struct State {
    int initError = 0;  // rp_InitReset returns it
    int inits = 0;
    int releases = 0;
    std::set<std::string> failing;  // "rp_GetPowerVCCINT", "AIN2" (rp_ApinGetValue of that pin), "rp_GetFreqCounter", "rp_AOpinSetValue"
    // rp_ApinGetValue: AOUT0..3 then AIN0..3 (rp_apin_t)
    std::array<float, 8> apin{0.1f, 0.2f, 0.3f, 0.4f, 1.0f, 1.5f, 2.0f, 2.5f};
    std::vector<std::pair<unsigned, float>> aoutSet;  // rp_AOpinSetValue calls
    uint32_t freq = 125000000;
    uint32_t axiStart = 0x1000000;
    uint32_t axiSize = 0x200000;
    std::vector<std::string> calls;  // every faked call in order
};

auto state() -> State&;
auto reset() -> void;

// /dev/mem: a sparse 32-bit word memory; a mapping is a copy of its page, written back on unmap.
class FakeMem : public monitor::MemPort {
   public:
    auto open() -> int override;
    auto map(int fd, uint32_t base, size_t size) -> void* override;
    auto unmap(void* addr, size_t size) -> int override;
    auto close(int fd) -> void override;

    std::map<uint32_t, uint32_t> words;  // address -> value; missing: 0
    bool failOpen = false;
    bool failMap = false;
    int opens = 0;
    int closes = 0;
    int maps = 0;
    int unmaps = 0;
    std::vector<uint32_t> mappedBases;

   private:
    struct Mapping {
        uint32_t base;
        size_t size;
        std::vector<uint32_t> buffer;
    };
    std::vector<Mapping> m_maps;
};

}  // namespace fakerp

#endif  // MONITOR_LIBRP_FAKE_H
