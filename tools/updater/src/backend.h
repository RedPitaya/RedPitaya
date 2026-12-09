/**
 * @brief The listings of the JSON mode on the updater library (board only).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef UPDATER_BACKEND_H
#define UPDATER_BACKEND_H

#include "cli.h"

namespace updater {

class LibraryBackend : public Backend {
   public:
    auto localFiles() -> std::vector<LocalFile> override;
    auto nightlyBuilds(std::vector<std::string>& files) -> bool override;
    auto productionBuilds(const std::string& user, const std::string& password, std::vector<std::string>& files) -> bool override;
    auto credentials() -> std::vector<std::string> override;
    auto md5(const std::string& path, std::string& hash) -> bool override;
    auto download(const std::string& url, const std::string& user, const std::string& password) -> bool override;
    auto isValid(const std::string& name) -> bool override;
    auto sizeOf(const std::string& name) -> std::optional<uint64_t> override;
    auto install(const std::string& name) -> int override;
};

}  // namespace updater

#endif  // UPDATER_BACKEND_H
