/**
 * @brief The old command line of calib (getopt clusters: -r, -rv, -wnm, -inf, ...), unchanged.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef CALIB_LEGACY_H
#define CALIB_LEGACY_H

// The old main of calib: the same output, exit codes and EEPROM writes as before.
int legacyMain(int argc, char** argv);

#endif  // CALIB_LEGACY_H
