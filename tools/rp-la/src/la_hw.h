/**
 * @brief What rp-la needs from librp-la: the capture through the C API (rp_la_api.h) and the
 *        decoders of CLAController. The board has LibLaHw, the unit tests a fake.
 *
 * The codes are those of librp (RP_OK = 0).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_LA_HW_H
#define RP_LA_HW_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "decoders.h"
#include "rle.h"

namespace latool {

// RP_DIGITAL_DIRECTION of rp_la_api.h
enum class Edge : int { None = 0, Low = 1, High = 2, Rising = 3, Falling = 4, Both = 5 };

class LaHw {
   public:
    virtual ~LaHw() = default;
    virtual auto open() -> int = 0;  // the LA unit and its DMA (/dev/uio/la, la_dma, rp_resmem)
    virtual auto close() -> int = 0;
    virtual auto enableRle(bool enable) -> int = 0;
    virtual auto setPolarity(uint32_t mask) -> int = 0;  // 0 basic, 0xffff inverted (la_pro "pro")
    virtual auto setTriggers(const std::array<Edge, kLines>& lines) -> int = 0;
    virtual auto run(uint32_t pre, uint32_t post, uint32_t decimation) -> int = 0;
    // Blocks until the FPGA stops the capture (librp-la has no timeout here).
    virtual auto waitData() -> int = 0;
    virtual auto softwareTrigger() -> int = 0;
    // The words of the last capture (2 bytes each) and the samples they hold, into `buffer`.
    virtual auto capturedWords(uint32_t& words) -> int = 0;
    virtual auto readWords(uint8_t* buffer, size_t bytes, uint32_t& words, uint64_t& samples) -> int = 0;
    // Memory the capture may take (the DMA ring and its copy).
    virtual auto ringBytes() -> uint64_t = 0;
    virtual auto usableMemory() -> uint64_t = 0;
    // The decoders (no board needed).
    virtual auto decode(const DecoderSpec& spec, const uint8_t* words, size_t bytes) -> std::vector<Packet> = 0;
    virtual auto annotation(DecoderType type, uint8_t control) -> std::string = 0;
};

// librp-la on the board.
auto boardLa() -> LaHw&;

}  // namespace latool

#endif  // RP_LA_HW_H
