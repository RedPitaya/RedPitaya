/**
 * @brief The option table of monitor and the fields of its JSON result.
 *
 * No librp: the table is also built on the build host (the golden files of --describe, the unit
 * tests).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef MONITOR_SPEC_H
#define MONITOR_SPEC_H

#include <cstdint>
#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/spec.h"

namespace monitor {

using rp::cli::FieldRef;

struct MonitorFields {
    // ams: the XADC channels, the slow analog inputs and outputs
    FieldRef amsId, amsName, amsDescription, amsValue, amsUnit, amsRaw, amsOk;
    // clock
    FieldRef clockHz;
    // reserved
    FieldRef reservedStart, reservedEnd, reservedSize;
    // fpga, dts, name, id
    FieldRef fpga, dts, modelName, modelId;
    // versions
    FieldRef verTool, verEcosystem, verEcosystemBuild, verOs, verFpga, verDts, verModelName, verModelId;
    // sdac
    FieldRef sdacName, sdacValueV;
    // read
    FieldRef readAddress, readValue;
    // write
    FieldRef writeAddress, writeValue;
};

struct Monitor {
    rp::cli::ToolSpec spec;
    MonitorFields fields;
};

auto makeMonitor(const rp::cli::board::Context& ctx) -> Monitor;

// The names of the AMS channels in the JSON result, in the order of AmsChannel (ams_channels.h).
auto amsNames() -> const std::vector<std::string>&;

// The size of the window of one read or write: one page of /dev/mem, as the old monitor mapped.
inline constexpr uint32_t kPageSize = 4096;
// The most registers one --read gives.
inline constexpr uint32_t kMaxReadCount = kPageSize / 4;

// The actions without a JSON form: their output is the text of librp or a live screen.
auto textOnlyActions() -> const std::vector<std::string>&;

// Does the command line take the new form (rp-cli)? Yes when an argument starts with "--"
// (--json, --describe, --help, --ams, ...). Everything else runs the old code (legacy.cpp)
// unchanged: the factory test scripts and the OS scripts use only those forms.
auto isNewForm(int argc, char** argv) -> bool;

}  // namespace monitor

#endif  // MONITOR_SPEC_H
