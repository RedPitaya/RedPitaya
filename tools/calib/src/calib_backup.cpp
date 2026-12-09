/**
 * @brief The backup file of calib for the new form.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "calib_backup.h"

#include <openssl/evp.h>

#include <cstdio>
#include <cstring>
#include <ctime>

namespace calibtool {

auto md5Hex(const uint8_t* data, size_t size) -> std::string {
    // as rp_UpdaterGetMD5: EVP MD5, lowercase hex
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int len = 0;
    EVP_MD_CTX* ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_md5(), nullptr);
    EVP_DigestUpdate(ctx, data, size);
    EVP_DigestFinal_ex(ctx, digest, &len);
    EVP_MD_CTX_free(ctx);
    std::string hex;
    char b[3];
    for (unsigned int i = 0; i < len; ++i) {
        std::snprintf(b, sizeof(b), "%02x", digest[i]);
        hex += b;
    }
    return hex;
}

auto parseMac(const std::string& text, uint8_t mac[6]) -> bool {
    unsigned int v[6];
    char tail = 0;
    if (std::sscanf(text.c_str(), "%x:%x:%x:%x:%x:%x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &tail) != 6) {
        return false;
    }
    for (int i = 0; i < 6; ++i) {
        if (v[i] > 0xff) {
            return false;
        }
        mac[i] = static_cast<uint8_t>(v[i]);
    }
    return true;
}

auto formatMac(const uint8_t mac[6]) -> std::string {
    char b[18];
    std::snprintf(b, sizeof(b), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return b;
}

auto unixToIso(uint64_t seconds) -> std::string {
    const auto t = static_cast<time_t>(seconds);
    struct tm tm {};
    gmtime_r(&t, &tm);
    char b[32];
    std::strftime(b, sizeof(b), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

auto makeBackup(int modelId, const std::string& modelName, const uint8_t mac[6], uint64_t timestamp, const std::vector<uint8_t>& zone)
    -> std::vector<uint8_t> {
    BackupHeader h;
    std::memset(&h, 0, sizeof(h));  // the padding too: the old code leaves it undefined, zero is one of its values
    h.model_id = static_cast<rp_HPeModels_t>(modelId);
    std::strncpy(h.model_name, modelName.c_str(), sizeof(h.model_name) - 1);
    std::memcpy(h.mac, mac, sizeof(h.mac));
    h.timestamp = timestamp;

    std::vector<uint8_t> body(reinterpret_cast<const uint8_t*>(&h), reinterpret_cast<const uint8_t*>(&h) + sizeof(h));
    body.insert(body.end(), zone.begin(), zone.end());
    const std::string md5 = md5Hex(body.data(), body.size());
    std::vector<uint8_t> file(md5.begin(), md5.end());
    file.insert(file.end(), body.begin(), body.end());
    return file;
}

auto parseBackup(const std::vector<uint8_t>& file) -> std::optional<BackupInfo> {
    if (file.size() <= kBackupHeadSize) {
        return std::nullopt;
    }
    BackupInfo info;
    info.md5.assign(file.begin(), file.begin() + kBackupMd5Size);
    std::memcpy(&info.header, file.data() + kBackupMd5Size, sizeof(BackupHeader));
    info.header.model_name[sizeof(info.header.model_name) - 1] = '\0';
    info.hashValid = md5Hex(file.data() + kBackupMd5Size, file.size() - kBackupMd5Size) == info.md5;
    info.zone.assign(file.begin() + kBackupHeadSize, file.end());
    return info;
}

}  // namespace calibtool
