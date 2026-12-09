/**
 * @brief The option table of the updater tool and the fields of its JSON result.
 *
 * No dependency on the updater library, curl or libzip: the table is also built on the host
 * (the --describe golden files, the unit tests).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef UPDATER_SPEC_H
#define UPDATER_SPEC_H

#include <string>
#include <utility>
#include <vector>

#include "rp-cli/spec.h"

namespace updater {

using rp::cli::FieldRef;

// The declared fields of the JSON result: only the listing actions have one.
struct UpdaterFields {
    // -l: the ecosystems downloaded to the board
    struct Local {
        FieldRef directory, name, version, build, commit, sizeBytes, valid;
    };
    Local local;
    // -r and -p: the ecosystems on a server
    struct Remote {
        FieldRef server, name, version, build, commit, url, latest;
    };
    Remote nightly, production;
    // --current: the installed ecosystem and OS
    struct Current {
        FieldRef version, build, commit, os;
    };
    Current current;
    // -m
    FieldRef md5Path, md5Hash;
    // -d, -n, -t, -e
    struct Download {
        FieldRef file, path, sizeBytes, valid, downloaded;
    };
    std::vector<std::pair<std::string, Download>> downloads;
    // -i, -e
    struct Install {
        FieldRef file, reboot, osMatches;
    };
    std::vector<std::pair<std::string, Install>> installs;
    auto download(const std::string& action) const -> const Download&;
    auto install(const std::string& action) const -> const Install&;
};

struct Updater {
    rp::cli::ToolSpec spec;
    UpdaterFields fields;
};

auto makeUpdater() -> Updater;

}  // namespace updater

#endif  // UPDATER_SPEC_H
