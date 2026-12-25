/**
 * @brief Command line of e3_i2c_controller on any E3Io.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef E3_I2C_CLI_H
#define E3_I2C_CLI_H

#include <cstdio>
#include <string>
#include <vector>

#include "e3_protocol.h"

// Return codes of -we and -wde; the first three are the codes of the module
constexpr int E3_EXIT_NO_REPLY = 3;

// args without the program name; returns the exit code
int e3Cli(const std::vector<std::string>& args, E3Io& io, FILE* out, FILE* err);

#endif  // E3_I2C_CLI_H
