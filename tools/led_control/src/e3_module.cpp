/**
 * @brief The I2C probe of the E3 extension module (moved here from the old main.cpp unchanged).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "e3_module.h"

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define EXPANDER_ADDR 0x10

bool checkExtensionModuleConnection(bool _muteWarnings) {
    int status;
    int fd;
    char buf[2];

    // Open the device.
    fd = open("/dev/i2c-0", O_RDWR);
    if (fd < 0) {
        if (!_muteWarnings)
            fprintf(stderr, "Cannot open the I2C device: %d\n", fd);
        return false;
    }

    // set slave address
    status = ioctl(fd, I2C_SLAVE_FORCE, EXPANDER_ADDR);
    if (status < 0) {
        close(fd);
        if (!_muteWarnings)
            fprintf(stderr, "Unable to set the I2C address: %d\n", status);
        return false;
    }

    int retVal = read(fd, buf, 1);
    close(fd);
    if (retVal < 0) {
        return false;
    }
    return true;
}
