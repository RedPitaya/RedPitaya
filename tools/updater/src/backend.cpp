/**
 * @brief The listings of the JSON mode on the updater library (board only).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "backend.h"

#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <system_error>

#include "options.h"
#include "rp-cli/error.h"
#include "rp_updater.h"

namespace fs = std::filesystem;

namespace updater {

auto LibraryBackend::localFiles() -> std::vector<LocalFile> {
    // rp_UpdaterInit reads the download directory (and creates it, as the old code does)
    try {
        if (rp_UpdaterInit() != RP_UP_OK) {
            rp::cli::fail(rp::cli::Exit::Generic, "Cannot read the download directory " + std::string(kDownloadDir));
        }
    } catch (const fs::filesystem_error& e) {
        rp::cli::Json details = rp::cli::Json::object();
        details["directory"] = kDownloadDir;
        rp::cli::fail(rp::cli::Exit::Generic, std::string("Cannot read the download directory: ") + e.what(), details, "Run as root.");
    }
    std::vector<std::string> names;
    rp_UpdaterGetDownloadedFilesList(names);
    std::vector<LocalFile> files;
    for (const auto& name : names) {
        LocalFile file;
        file.name = name;
        rp_UpdaterIsValidDownloadedFile(name, &file.valid);
        std::error_code ec;
        const auto size = fs::file_size(std::string(kDownloadDir) + "/" + name, ec);
        if (!ec) {
            file.sizeBytes = size;
        }
        files.push_back(std::move(file));
    }
    return files;
}

auto LibraryBackend::nightlyBuilds(std::vector<std::string>& files) -> bool {
    return rp_UpdaterGetNBAvailableFilesList(files) != RP_UP_ERR;
}

auto LibraryBackend::productionBuilds(const std::string& user, const std::string& password, std::vector<std::string>& files) -> bool {
    return rp_UpdaterGetProductionAvailableFilesList(files, user, password) != RP_UP_ERR;
}

auto LibraryBackend::credentials() -> std::vector<std::string> {
    std::vector<std::string> lines;
    std::ifstream file(CRED_PATH);
    std::string line;
    while (file && std::getline(file, line)) {
        lines.push_back(line);
    }
    return lines;
}

namespace {

// Only the result of a download: the JSON mode prints no progress.
class DoneCallback : public CUpdaterCallback {
   public:
    void downloadDone(std::string, bool success) override { ok = success; }
    bool ok = false;
};

}  // namespace

auto LibraryBackend::md5(const std::string& path, std::string& hash) -> bool {
    return rp_UpdaterGetMD5(path, &hash) == RP_UP_OK;
}

auto LibraryBackend::download(const std::string& url, const std::string& user, const std::string& password) -> bool {
    rp_UpdaterInit();  // the download directory, as the old code
    DoneCallback callback;
    rp_UpdaterSetCallback(&callback);
    const int ret = rp_UpdaterDownloadFileAsync(url, user, password);
    if (ret == RP_UP_OK) {
        rp_UpdaterWaitDownloadFile();
    }
    rp_UpdaterRemoveCallback();
    rp_UpdaterRelease();
    return ret == RP_UP_OK && callback.ok;
}

auto LibraryBackend::isValid(const std::string& name) -> bool {
    bool valid = false;
    rp_UpdaterIsValidDownloadedFile(name, &valid);
    return valid;
}

auto LibraryBackend::sizeOf(const std::string& name) -> std::optional<uint64_t> {
    std::error_code ec;
    const auto size = fs::file_size(std::string(kDownloadDir) + "/" + name, ec);
    return ec ? std::nullopt : std::optional<uint64_t>(size);
}

auto LibraryBackend::install(const std::string& name) -> int {
    // as install() of main.cpp: stop the services, then copy the ecosystem
    if (std::system("systemctl stop redpitaya_e3_controller.service") != 0 || std::system("systemctl stop redpitaya_nginx.service") != 0) {
        return -1;
    }
    rp_UpdaterInit();
    return rp_UpdaterUpdateBoardEcosystem(name, false);
}

}  // namespace updater
