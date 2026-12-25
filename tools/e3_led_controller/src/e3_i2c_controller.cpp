/**
 * @brief e3_i2c_controller: commands to the QSPI eMMC module on the E3 connector over I2C.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <unistd.h>

#include <cstdio>
#include <string>
#include <vector>

#include "e3_bus.h"
#include "e3_i2c_cli.h"

namespace {

// The bus stays locked while the tool runs: a command and its reply belong together
class E3I2c : public E3Io {
   public:
    ~E3I2c() override {
        if (m_fd >= 0)
            close(m_fd);
    }
    bool write(const E3Frame& frame) override { return ready() && ::write(m_fd, frame.data(), frame.size()) == (ssize_t)frame.size(); }
    bool read(E3Frame& frame) override { return ready() && ::read(m_fd, frame.data(), frame.size()) == (ssize_t)frame.size(); }

   private:
    bool ready() {
        if (m_fd < 0)
            m_fd = e3OpenLocked();
        return m_fd >= 0;
    }
    int m_fd = -1;
};

}  // namespace

int main(int argc, char** argv) {
    E3I2c io;
    return e3Cli(std::vector<std::string>(argv + 1, argv + argc), io, stdout, stderr);
}
