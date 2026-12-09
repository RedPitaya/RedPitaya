/**
 * @brief Is the E3 extension module connected: it answers on I2C (/dev/i2c-0, address 0x10).
 *
 * The module watches the heartbeat LED and resets the board when it stops, so led_control does
 * not turn the red LED off while it is connected (unless forced). Used by both forms of the tool;
 * the unit tests on the build host replace it with a fake.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LED_CONTROL_E3_MODULE_H
#define LED_CONTROL_E3_MODULE_H

// true if the expander of the module answers; _muteWarnings: no message on stderr when the I2C
// device can not be opened or addressed.
bool checkExtensionModuleConnection(bool _muteWarnings);

#endif  // LED_CONTROL_E3_MODULE_H
