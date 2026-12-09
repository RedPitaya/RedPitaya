/**
 * @brief The rp-cli side of the updater: which command lines it takes, the JSON form of the
 *        listings, and the way back to the old code for everything else.
 *
 * The option table parses the whole command line. In the text mode an action runs the old body
 * (main.cpp legacyMain) with its old form, so its text and exit codes stay as they were.
 *
 * No dependency on the updater library, curl or libzip: built on the host for the unit tests with a
 * fake Backend.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef UPDATER_CLI_H
#define UPDATER_CLI_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "rp-cli/output.h"
#include "rp-cli/parse.h"
#include "updater_spec.h"

namespace updater {

// The folders the updater library lists and downloads from (rp_updater_curl.h).
inline constexpr const char* kNightlyServer = "https://downloads.redpitaya.com/downloads/Unify/nightly_builds/";
inline constexpr const char* kProductionServer = "https://downloads.redpitaya.com/production/ecosystem/";
inline constexpr const char* kDownloadDir = "/home/redpitaya/ecosystems";

// One archive in the download directory.
struct LocalFile {
    std::string name;
    bool valid = false;
    std::optional<uint64_t> sizeBytes;
};

// What the listings read: the updater library on the board, a fake in the unit tests.
class Backend {
   public:
    virtual ~Backend() = default;
    // The archives of kDownloadDir, sorted by name (rp_UpdaterGetDownloadedFilesList).
    virtual auto localFiles() -> std::vector<LocalFile> = 0;
    // The file names on the server, oldest first; false: the server could not be read.
    virtual auto nightlyBuilds(std::vector<std::string>& files) -> bool = 0;
    virtual auto productionBuilds(const std::string& user, const std::string& password, std::vector<std::string>& files) -> bool = 0;
    // The lines of /opt/redpitaya/prod_cred.txt (user, password); empty if it can not be read.
    virtual auto credentials() -> std::vector<std::string> = 0;
    // md5 of a file; false: it can not be read.
    virtual auto md5(const std::string& path, std::string& hash) -> bool = 0;
    // Downloads url into kDownloadDir (file name: the last part of the url); false: failed.
    virtual auto download(const std::string& url, const std::string& user, const std::string& password) -> bool = 0;
    // A file of kDownloadDir: complete (md5.txt matches), its size.
    virtual auto isValid(const std::string& name) -> bool = 0;
    virtual auto sizeOf(const std::string& name) -> std::optional<uint64_t> = 0;
    // Stops the web services and installs a file of kDownloadDir; 0: done (a reboot is needed).
    virtual auto install(const std::string& name) -> int = 0;
};

// The parts of a file name "ecosystem-2.07-902-1a2b3c4d5.zip" (production: "..._9f8e7d6c5.zip").
struct EcosystemName {
    std::optional<std::string> version;
    std::optional<uint64_t> build;
    std::optional<std::string> commit;
};
auto parseEcosystemName(const std::string& fileName) -> EcosystemName;

// The installed versions: "Version:", "Build:", "Commit:" of opt/redpitaya/version.txt and the first
// line of root/.version under root ("/" on the board).
struct CurrentVersion {
    std::optional<std::string> version;
    std::optional<uint64_t> build;
    std::optional<std::string> commit;
    std::optional<std::string> os;
};
auto readCurrentVersion(const std::string& root) -> CurrentVersion;

// The old command line (without the program name) for the action and options of a text-mode run
// of the table: "-n 902 -v --quiet" -> {"-v", "-n", "902"}. No action: empty (the old usage).
auto legacyArgs(const rp::cli::Values& values) -> std::vector<std::string>;

// Runs the old body with these arguments (main.cpp; a fake in the tests); returns its exit code.
using LegacyRunner = std::function<int(const std::vector<std::string>& args)>;

// The body of run(spec): --current in both modes; in the text mode every other action through the
// old body (its text and exit codes); in JSON mode every action but -w on the Backend.
auto dispatch(const Updater& updater, const rp::cli::Values& values, rp::cli::Output& out, Backend& backend, const LegacyRunner& legacy,
              const std::string& root = "/") -> int;

}  // namespace updater

#endif  // UPDATER_CLI_H
