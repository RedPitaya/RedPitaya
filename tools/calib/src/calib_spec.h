/**
 * @brief The option table of the new form of calib (rp-cli) and the fields of its JSON result.
 *
 * No dependency on librp or the calibration library: the table is also built on the host (the
 * --describe golden files, the unit tests).
 *
 * The old forms (single-dash getopt clusters: -r, -rv, -u, -wnm, -inf, ...) never reach this
 * table: main() runs them with the old code (legacy.cpp) unless an argument starts with "--".
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef CALIB_SPEC_H
#define CALIB_SPEC_H

#include <map>
#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/files.h"
#include "rp-cli/spec.h"

namespace calibtool {

using rp::cli::FieldRef;

// The report of a calibration zone: the result of read and, after the change, of every
// destructive action.
struct ReportFields {
    FieldRef model, zone, source, inUse, sameAsFactory;
    // zones[]: both zones of the EEPROM
    FieldRef zoneName, zoneReadable, zoneFormatId, zoneFormat, zoneWriteCount, zoneSizeBytes, zoneTimestamp, zoneCommit, zoneBroken, zoneSource;
    FieldRef paramId, paramName, paramValue;
    // sets[]: the values of the zone shown, one per set and channel
    FieldRef setName, setChannel, setGain, setOffset, setBaseScaleV, setCalibValue;
    FieldRef setFilterAa, setFilterBb, setFilterPp, setFilterKk;
    FieldRef setSource, setFactoryGain, setFactoryOffset, setDefaultGain, setDefaultOffset;
};

// backup and backup_info: the header of a backup file (the format of the old -rb)
struct BackupFields {
    FieldRef md5, hashValid, modelId, modelName, mac, created, calibSizeBytes, formatId, format;
};

// backup_info only: the file and how it fits this board
struct BackupInfoFields {
    FieldRef file, sizeBytes, matchesModel, matchesMac;
};

struct Calib {
    rp::cli::ToolSpec spec;
    // per action: read, backup and the destructive actions (backup_info has none)
    std::map<std::string, ReportFields> report;
    BackupFields backup;      // action backup
    BackupFields backupInfo;  // action backup_info
    BackupInfoFields info;
    rp::cli::files::OutputDecl out;  // --out of backup
    // "ran": the old form a destructive action ran, one declaration per action
    std::vector<std::pair<std::string, FieldRef>> ran;
};

// The actions that return the calibration report: read, backup and the destructive ones.
auto reportActions() -> std::vector<std::string>;

// The destructive actions and the old flag of each: write -w, restore -wb, factory_reset -d,
// defaults -i, to_old -o.
auto destructiveActions() -> const std::vector<std::string>&;

auto makeCalib(const rp::cli::board::Context& ctx) -> Calib;

// True when the command line is the new form: an argument starts with "--" (longer than "--").
// Everything else (every form of the factory scripts, -h, no arguments) is the old form.
auto isNewForm(int argc, char** argv) -> bool;

}  // namespace calibtool

#endif  // CALIB_SPEC_H
