/**
 * @brief /dev/mem.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "devmem.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

namespace monitor {

namespace {

class DevMem : public MemPort {
   public:
    auto open() -> int override { return ::open("/dev/mem", O_RDWR | O_SYNC); }
    auto map(int fd, uint32_t base, size_t size) -> void* override { return ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, base); }
    auto unmap(void* addr, size_t size) -> int override { return ::munmap(addr, size); }
    auto close(int fd) -> void override { ::close(fd); }
};

MemPort* g_port = nullptr;

}  // namespace

auto memPort() -> MemPort& {
    static DevMem devMem;
    return g_port != nullptr ? *g_port : devMem;
}

auto setMemPort(MemPort* port) -> void {
    g_port = port;
}

}  // namespace monitor
