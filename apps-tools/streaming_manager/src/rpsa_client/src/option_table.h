/**
 * @brief The one table of the options of rpsa_client: getopt, the option lines of --help and --describe
 *        are made from it. The values are still checked by the parser (options.cpp), per option code.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RPSA_OPTION_TABLE_H
#define RPSA_OPTION_TABLE_H

#include <getopt.h>

#include <string>
#include <vector>

#include "rp-cli/json.h"

namespace ClientOptions {

// The modes, as bits of OptionRow::modes.
enum ModeBit : unsigned { DETECT = 1, CONFIG = 2, REMOTE = 4, STREAM = 8, DAC = 16, GPIO = 32, ALL_MODES = 63 };

struct ModeRow {
    unsigned bit;
    const char* name;       // the action of --describe and the help section: detect, config, ...
    char key;               // -d
    const char* longKey;    // --detect
    std::vector<const char*> longAliases;  // --out-streaming
    const char* help;       // one line for --describe
};

struct OptionRow {
    unsigned modes;          // getopt takes it in these modes
    unsigned listed;         // the option lines of these help sections show it (0: the overview only)
    char shortName;          // 0: long only
    const char* longName;    // without the dashes; nullptr: short only
    std::vector<const char*> longAliases;
    int code;                // what getopt returns
    bool hasArg;
    const char* left;        // the left column of --help: "-t, --timeout=SEC"
    const char* help;        // the right column, lines with \n (a line may start with spaces of its own)
    // --describe: one option per name; rows of the same name (in several modes) are one option
    const char* name;
    const char* type;        // flag, string, enum, path, duration, size, uint, key_value
    const char* unit;        // "" none
    std::vector<const char*> choices;
    double minimum;          // NaN: none
    double maximum;
    const char* def;         // "" none
    bool required;           // required in its modes
    bool repeatable;
    const char* describeHelp;  // "" : the help text in one line
};

auto modes() -> const std::vector<ModeRow>&;
auto rows() -> const std::vector<OptionRow>&;

// getopt_long for a mode: the long options (terminated) and the short ones (":" first).
struct Getopt {
    std::vector<option> longOptions;
    std::string shortOptions;
};
auto getoptFor(unsigned mode) -> const Getopt&;

// The option lines of a help section ("detect", ...), or of the overview ("" : the common options).
auto optionLines(const std::string& section) -> std::string;

// The description of --describe (rp-cli-describe/1); --describe prints it on one line, as the
// console tools on rp-cli do. tools/golden keeps it as a golden file and makes the README from it.
auto describe(const std::string& version, const std::string& revision) -> rp::cli::Json;

}  // namespace ClientOptions

#endif
