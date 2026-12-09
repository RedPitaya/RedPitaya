/**
 * @brief The backup file of calib (old -rb, -s, -wb) for the new form: build and parse it.
 *
 * Layout, as the old code writes it (rp_eeprom.h, legacy.cpp readBackup):
 *   [32 bytes: MD5 of the rest, lowercase hex][BackupHeader, raw][the zone as read from the EEPROM]
 * The header is the raw struct of the board (ARM EABI: 56 bytes); the new form writes the same
 * bytes, so old -s and -wb accept its files and the new form reads files of the old -rb.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef CALIB_BACKUP_H
#define CALIB_BACKUP_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "rp_hw-profiles.h"

namespace calibtool {

// The same layout as BackupHeader of rp_eeprom.h (which needs librp, so it is not included here).
struct BackupHeader {
    rp_HPeModels_t model_id;
    char model_name[32];
    uint8_t mac[6];
    uint64_t timestamp;  // Unix time
};

static_assert(sizeof(BackupHeader) == 56, "the header of the old -rb (ARM EABI and x86-64 alike)");

constexpr size_t kBackupMd5Size = 32;
constexpr size_t kBackupHeadSize = kBackupMd5Size + sizeof(BackupHeader);

auto md5Hex(const uint8_t* data, size_t size) -> std::string;

// "XX:XX:XX:XX:XX:XX" -> 6 bytes; false when it is not a MAC address.
auto parseMac(const std::string& text, uint8_t mac[6]) -> bool;
auto formatMac(const uint8_t mac[6]) -> std::string;

// Unix time -> "2026-12-09T10:20:30Z".
auto unixToIso(uint64_t seconds) -> std::string;

auto makeBackup(int modelId, const std::string& modelName, const uint8_t mac[6], uint64_t timestamp, const std::vector<uint8_t>& zone)
    -> std::vector<uint8_t>;

struct BackupInfo {
    std::string md5;  // as stored
    bool hashValid = false;
    BackupHeader header{};
    std::vector<uint8_t> zone;
};

// nullopt: the file is not longer than the MD5 and the header (the old -s: "Invalid backup data").
auto parseBackup(const std::vector<uint8_t>& file) -> std::optional<BackupInfo>;

}  // namespace calibtool

#endif  // CALIB_BACKUP_H
