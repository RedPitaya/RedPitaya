/**
 * @brief The reserved DMA memory (rp_resmem) between rp-generate --axi and rp-acquire --axi.
 *
 * The generator and the acquisition take their buffers from one region, and librp keeps account of
 * them only inside its process; an output plays from the memory after rp-generate has ended. So the
 * tools ask the FPGA registers what is in use (rp_AxiGetUsedRanges) and place their buffers in the
 * rest, under a short lock (AxiMemLock) so that two tools do not choose the same place.
 *
 *   AxiMemLock lock(api.root());
 *   const auto used = axiInUse(api, api.root(), 1, false);       // rp-generate sets output 1
 *   const auto at = axiPlace(region, used, bytes, kAxiAlign, true);     // from the top of the region
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_SCOPE_AXI_MEM_H
#define RP_SCOPE_AXI_MEM_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "hw.h"

namespace rp::scope {

struct AxiUse {
    bool generator = false;  // an output plays from it; else an input writes into it
    int channel = 1;         // 1-based
    uint32_t start = 0;      // the first byte
    uint32_t end = 0;        // after the last byte
};

// librp maps a buffer from its start: the start is a multiple of the page (axi_manager.cpp osc_axi_map)
constexpr uint32_t kAxiAlign = 4096;

struct AxiRegion {
    uint32_t start = 0;
    uint32_t size = 0;
};

// What the FPGA uses of the region now, without what the caller sets again:
//  - every output in the AXI mode but `skipOutput` (1-based; 0: none): it plays after its program ended;
//  - the inputs with the AXI bit, only while another process holds the fast_adc lock (a bit stays
//    set when a program ends without clearing it), and none when the caller is the acquisition
//    (`acquisition`: the inputs are its own).
// E_HW if the registers can not be read.
auto axiInUse(Hw& api, const std::string& root, int skipOutput, bool acquisition) -> std::vector<AxiUse>;

// The start of a free piece of `bytes` in the region outside `used`, aligned to `align` (a power of
// 2): the lowest one, or the highest with fromTop; nullopt if none is large enough.
auto axiPlace(const AxiRegion& region, const std::vector<AxiUse>& used, uint64_t bytes, uint32_t align, bool fromTop) -> std::optional<uint32_t>;

// The largest free piece of the region outside `used`.
auto axiLargestFree(const AxiRegion& region, const std::vector<AxiUse>& used) -> uint64_t;

// "output 1 at 0x1E000000-0x1E200000 (2 MiB)"
auto axiUseName(const AxiUse& use) -> std::string;

// E_BUSY: `bytes` do not fit next to what others use; the details list the uses and the remedy
// names rp-generate --stop for an output that holds memory.
[[noreturn]] auto axiNoRoom(uint64_t bytes, const AxiRegion& region, const std::vector<AxiUse>& used, const char* option) -> void;

// The lock while a tool chooses its place and writes it into the FPGA: flock on
// <root>/run/redpitaya/lock/axi_mem.lock, waited for up to 2 s (E_BUSY then); dropped by the
// destructor or by the kernel when the process ends.
class AxiMemLock {
   public:
    explicit AxiMemLock(const std::string& root);
    ~AxiMemLock();
    AxiMemLock(const AxiMemLock&) = delete;
    auto operator=(const AxiMemLock&) -> AxiMemLock& = delete;

   private:
    int m_fd = -1;
};

}  // namespace rp::scope

#endif  // RP_SCOPE_AXI_MEM_H
