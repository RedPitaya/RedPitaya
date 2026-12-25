/**
 * @brief The I2C line of the E3 extension module: /dev/i2c-0, address 0x10.
 *
 * The module gives the reply to a command once, to the first read after it, whoever reads.
 * e3_led_controller reads the module every second to see that it is there, so a command and its
 * reply, and that read, are done under one lock.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef E3_BUS_H
#define E3_BUS_H

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define E3_I2C_DEV "/dev/i2c-0"
#define E3_I2C_ADDR 0x10

// Opens the bus, selects the module and takes the lock; close() releases it. Without the lock
// after a second it goes on anyway: a stuck process must not block a power command.
// Returns the descriptor, -1 when the device can not be opened, -2 when the address is refused.
inline int e3OpenLocked() {
    int fd = open(E3_I2C_DEV, O_RDWR | O_CLOEXEC);
    if (fd < 0)
        return -1;
    if (ioctl(fd, I2C_SLAVE_FORCE, E3_I2C_ADDR) < 0) {
        close(fd);
        return -2;
    }
    for (int i = 0; i < 100 && flock(fd, LOCK_EX | LOCK_NB) != 0; i++)
        usleep(10000);
    return fd;
}

#endif  // E3_BUS_H
