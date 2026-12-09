/**
 * @brief The physical memory of the board (/dev/mem) behind an interface, so that the unit tests
 *        on the build host give a buffer instead.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef MONITOR_DEVMEM_H
#define MONITOR_DEVMEM_H

#include <cstddef>
#include <cstdint>

namespace monitor {

class MemPort {
   public:
    virtual ~MemPort() = default;
    // open("/dev/mem", O_RDWR | O_SYNC): a descriptor, or -1 with errno
    virtual auto open() -> int = 0;
    // mmap of `size` bytes at the physical address `base` (page aligned): (void*)-1 on a failure
    virtual auto map(int fd, uint32_t base, size_t size) -> void* = 0;
    virtual auto unmap(void* addr, size_t size) -> int = 0;
    virtual auto close(int fd) -> void = 0;
};

// /dev/mem, unless a test has set another port.
auto memPort() -> MemPort&;
// nullptr: /dev/mem again.
auto setMemPort(MemPort* port) -> void;

}  // namespace monitor

#endif  // MONITOR_DEVMEM_H
