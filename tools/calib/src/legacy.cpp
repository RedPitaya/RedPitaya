/**
 * $Id: calib.cpp 1246 2024-02-22 $
 *
 * @brief Red Pitaya FE & BE calibration utility: the old forms (calib -r, -w, -d, -i, ...).
 *
 * Moved from calib.cpp unchanged except the name of main (legacyMain, see main.cpp): the factory
 * scripts depend on its exact output and exit codes.
 *

 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <stdio.h>
#include <stdlib.h>
#include <sys/param.h>
#include <unistd.h>
#include <algorithm>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "common/rp_updater_common.h"
#include "common/version.h"
#include "rp.h"
#include "legacy.h"
#include "rp_eeprom.h"
#include "rp_hw-profiles.h"

// #define DEBUG

/** Minimal number of command line arguments */
#define MINARGS 2

using namespace std;

/** Program name */
const char* g_argv0 = NULL;

/** Print usage information */
void usage() {
    const char* format =
        "%s version %s-%s\n"
        "\n"
        "Usage: %s [OPTION]...\n"
        "\n"
        "OPTIONS:\n"
        "\t-r               Read calibration values from eeprom (to stdout).\n"
        "\t                 The -n flag has no effect. The system automatically determines the type of stored data.\n"
        "\t                 Examples: -r, -rf, -rv, -rvf, -rx, -rfx, -rvx, -rvfx.\n"

        "\n"
        "\t-w               Write calibration values to eeprom (from stdin).\n"
        "\t                 Examples: -w, -wf, -wn, -wfn, -wmn, -wfmn\n"
        "\n"
        "\t-d               Reset calibration values in eeprom from factory zone. (-n flag converts to new version 5 format)\n"
        "\t                 Conversion to version 6 is impossible, as the calibration will not be valid. The only solution is recalibration and using the -in6 flag for version "
        "6.\n"
        "\t                 Examples: -d, -dn\n"
        "\n"
        "\t-i               Reset calibration values in eeprom by default\n"
        "\t                 Examples: -i, -if, -in, -inf, -in5, -inf5, -in6, -inf6, -ie, -ief, -ine, -inef, -ine5, -inef5, -ine6, -inef6.\n"
        "\n"
        "\t-o               Converts the calibration from the user zone to the old calibration format. For ecosystem versions 0.98 to 1.04.\n"
        "\n"
        "\t-b               Binary input and output mode. Works only with the -r and -w flags.\n"
        "\t                 (Example: calib -rb > backup.bin, cat backup.bin | calib -wb).\n"
        "\t-s [FILE_NAME]   Displays information about the backup.\n"
        "\t                 (Example: calib -s backup.bin, calib -s -u backup.bin, calib -s -v backup.bin\n"

        "\n"
        "Modifiers for output:\n"
        "\t-v    Produce verbose output.\n"
        "\t-h    Print this info.\n"
        "\t-x    Print in hex.\n"
        "\t-u    Print stored calibration in unified format.\n"
        "\n"
        "Modifiers for input:\n"
        "\t-f    Use factory address space.\n"
        "\t-m    Modify specific parameter in universal calibration\n"
        "\t-n    Flag for working with the new calibration storage format.\n"
        "\t-e    Disables the ADC filter completely in the FPGA when the calibration is reset to default.\n"
        "\t-5    Using version 5 of the parameters.\n"
        "\t-6    Using version 6 of the parameters.\n"
        "\n\n"
        "Calibration parameter versions:\n"
        "\t1 - Old version for boards: 125-14\n"
        "\t2 - Old version for boards: 250-12\n"
        "\t3 - Old version for boards: 125-14 4 channel\n"
        "\t4 - Old version for boards: 122-16\n"
        "\t5 - Universal calibration parameters. Used in all board versions. Calibration occurs in the API.\n"
        "\t6 - Universal calibration parameters. Used in all board versions. Calibration occurs in the FPGA.\n"
        "\n";

    fprintf(stderr, format, g_argv0, VERSION_STR, REVISION_STR, g_argv0);
}

/** Write calibration data, obtained from stdin, to eeprom */
int WriteCalib(rp_HPeModels_t model, bool factory, bool is_new, bool is_modify) {
    std::vector<char> delimiter = {' ', ',', ':', ';', '\t', '\n', '\r'};

    char buf[4096];

    uint8_t* buff = NULL;
    uint16_t size = 0;
    int ret = rp_CalibGetEEPROM(&buff, &size, factory);

    if (ret || !buff || !size) {
        free(buff);
        fprintf(stderr, "ERROR: Read failed!\n");
        return ret;
    }
    uint8_t dataStruct = buff[0];
    uint8_t wp = buff[1];

    rp_eepromWpData_t eeprom;
    rp_eepromUniData_t new_eeprom;

    /* Get new values from stdin - up to eCalParEnd */
    if (fgets(buf, sizeof(buf), stdin) == NULL) {
        return -1;
    }

    std::vector<std::string> in_params = split(buf, delimiter);

    if (is_modify && !is_new) {
        free(buff);
        fprintf(stderr, "ERROR: Invalid flag combination!\n");
        return -1;
    }

    if (is_new && in_params.size() & 0x1) {
        free(buff);
        fprintf(stderr, "ERROR: Invalid number of parameters. Must be a multiple of 2!\n");
        return -1;
    }

    if (in_params.size() == 0) {
        free(buff);
        fprintf(stderr, "ERROR: No calibration parameters\n");
        return -1;
    }

    try {
        int calibSize = 0;
        if (!is_modify) {

            calibSize = is_new ? MAX_UNIVERSAL_ITEMS_COUNT : getCalibSize(model);
            if (calibSize < 0)
                return -1;

            size_t i = 0;
            size_t j = 0;
            for (i = 0; i < in_params.size() && i < (size_t)calibSize; i++, j++) {
                if (is_new) {
                    new_eeprom.item[j].id = stoi(in_params[i]);
                    i++;
                    new_eeprom.item[j].value = stoi(in_params[i]);
                } else {
                    eeprom.feCalPar[j] = stoi(in_params[i]);
                }
            }
            new_eeprom.count = j;
        } else {
            memcpy(&new_eeprom, buff, size);

            calibSize = is_new ? MAX_UNIVERSAL_ITEMS_COUNT : getCalibSize(model);
            if (calibSize < 0)
                return -1;

            size_t i = 0;
            for (i = 0; i < in_params.size() && i < (size_t)calibSize; i++) {
                int idx = -1;
                for (int z = 0; z < new_eeprom.count; z++) {
                    if (new_eeprom.item[z].id == stoi(in_params[i])) {
                        idx = z;
                        break;
                    }
                }
                if (idx == -1) {
                    free(buff);
                    fprintf(stderr, "ERROR: Can't find calibration parameter id = %s\n", in_params[i].c_str());
                    return -1;
                }
                i++;
                new_eeprom.item[idx].value = stoi(in_params[i]);
                ;
            }
        }
    } catch (const std::out_of_range& e) {
        fprintf(stderr, "ERROR: Error reading calibration parameters\n");
        return -1;
    }
#ifdef DEBUG
    // Debug output
    if (is_new) {
        for (int i = 0; i < new_eeprom.count; i++) {
            fprintf(stdout, "(%20d,%20d)", new_eeprom.item[i].id, new_eeprom.item[i].value);
        }
    } else {
        for (int i = 0; i < calibSize; i++) {
            fprintf(stdout, "%20d", eeprom.feCalPar[i]);
        }
        fprintf(stdout, "\n");
    }
#endif
    eeprom.dataStructureId = dataStruct;
    new_eeprom.dataStructureId = RP_HW_PACK_ID_V6;
    eeprom.wpCheck = wp + 1;
    new_eeprom.wpCheck = wp + 1;
    rp_calib_params_t calib;
    uint8_t* wbuff = is_new ? (uint8_t*)&new_eeprom : (uint8_t*)&eeprom;
    size = is_new ? sizeof(rp_eepromUniData_t) : sizeof(rp_eepromWpData_t);
    ret = rp_CalibConvertEEPROM(wbuff, size, &calib);
    if (ret) {
        fprintf(stderr, "ERROR: Convert data failed!\n");
        return ret;
    }
    free(buff);
    ret = rp_CalibrationWriteParams(calib, factory);
    return ret;
}

void writeBackup(bool factory) {
    std::vector<char> all_data;
    if (!readStdinToVector(all_data) || all_data.empty()) {
        exit(EXIT_FAILURE);
    }

    constexpr size_t MD5_SIZE = 32;
    constexpr size_t HEADER_SIZE = sizeof(BackupHeader);
    constexpr size_t FULL_HEADER_SIZE = MD5_SIZE + HEADER_SIZE;

    if (all_data.size() <= FULL_HEADER_SIZE) {
        fprintf(stderr, "ERROR: Input data too small!\n");
        exit(EXIT_FAILURE);
    }

    BackupHeader file_header;
    memcpy(&file_header, all_data.data() + MD5_SIZE, HEADER_SIZE);

    // Verify board model
    rp_HPeModels_t board_model;
    if (!getBoardModel(board_model)) {
        exit(EXIT_FAILURE);
    }

    if (file_header.model_id != board_model) {
        fprintf(stderr, "ERROR: Backup is from different board model!\n");
        exit(EXIT_FAILURE);
    }

    // Verify board MAC address
    uint8_t board_mac[6];
    if (!getBoardMAC(board_mac)) {
        exit(EXIT_FAILURE);
    }

    if (memcmp(file_header.mac, board_mac, sizeof(board_mac)) != 0) {
        fprintf(stderr, "ERROR: Backup is from different board (MAC mismatch)!\n");
        exit(EXIT_FAILURE);
    }

    // Calculate MD5 of data portion (excluding MD5 hash, including header and calibration)
    std::string hash;
    const auto data_span = std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(all_data.data() + MD5_SIZE), all_data.size() - MD5_SIZE);

    if (rp_UpdaterGetMD5(std::vector<uint8_t>(data_span.begin(), data_span.end()), &hash) != RP_UP_OK) {
        fprintf(stderr, "ERROR: MD5 calculation error!\n");
        exit(EXIT_FAILURE);
    }

    // Verify hash matches
    auto file_hash = bytesToAsciiString(all_data, MD5_SIZE);
    if (file_hash != hash) {
        fprintf(stderr, "ERROR: MD5 does not match the data!\n");
        exit(EXIT_FAILURE);
    }

    // Convert and write calibration data (after full header)
    rp_calib_params_t calib;
    int ret = rp_CalibConvertEEPROM(reinterpret_cast<uint8_t*>(all_data.data() + FULL_HEADER_SIZE), all_data.size() - FULL_HEADER_SIZE, &calib);
    if (ret) {
        fprintf(stderr, "ERROR: Convert data failed!\n");
        exit(EXIT_FAILURE);
    }

    ret = rp_CalibrationWriteParamsEx(calib, factory);
    if (ret) {
        fprintf(stderr, "ERROR: Write failed!\n");
        exit(EXIT_FAILURE);
    }

    exit(EXIT_SUCCESS);
}

void readBackup(bool factory) {
    // Get board information
    rp_HPeModels_t board_model;
    if (!getBoardModel(board_model)) {
        exit(EXIT_FAILURE);
    }

    std::string board_model_name;
    if (!getBoardModelName(board_model_name)) {
        exit(EXIT_FAILURE);
    }

    uint8_t board_mac[6];
    if (!getBoardMAC(board_mac)) {
        exit(EXIT_FAILURE);
    }

    uint64_t timestamp = static_cast<uint64_t>(time(nullptr));

    // Retrieve calibration data from EEPROM
    uint8_t* buff = nullptr;
    uint16_t size = 0;
    int ret = rp_CalibGetEEPROM(&buff, &size, factory);
    if (ret) {
        fprintf(stderr, "ERROR: Read failed!\n");
        exit(EXIT_FAILURE);
    }

    // Prepare backup header
    BackupHeader header;
    header.model_id = board_model;
    memset(header.model_name, 0, sizeof(header.model_name));
    strncpy(header.model_name, board_model_name.c_str(), sizeof(header.model_name) - 1);
    header.model_name[sizeof(header.model_name) - 1] = '\0';
    memcpy(header.mac, board_mac, sizeof(header.mac));
    header.timestamp = timestamp;

    // Build data for MD5: [BackupHeader][calibration data]
    std::vector<uint8_t> data_for_hash;
    data_for_hash.reserve(sizeof(BackupHeader) + size);
    data_for_hash.insert(data_for_hash.end(), reinterpret_cast<const uint8_t*>(&header), reinterpret_cast<const uint8_t*>(&header) + sizeof(BackupHeader));
    data_for_hash.insert(data_for_hash.end(), buff, buff + size);

    // Calculate MD5 of header + calibration data
    std::string hash;
    if (rp_UpdaterGetMD5(data_for_hash, &hash) != RP_UP_OK) {
        fprintf(stderr, "ERROR: MD5 error!\n");
        exit(EXIT_FAILURE);
    }

    // Output format: [32 bytes MD5][BackupHeader][calibration data]
    std::cout.write(hash.c_str(), hash.size());
    std::cout.write(reinterpret_cast<const char*>(&header), sizeof(BackupHeader));
    std::cout.write(reinterpret_cast<const char*>(buff), size);

    exit(EXIT_SUCCESS);
}

int legacyMain(int argc, char** argv) {
    g_argv0 = argv[0];
    int ret = 0;

    if (argc < MINARGS) {
        usage();
        exit(EXIT_FAILURE);
    }

    /* Parse options */
    const char* optstring = "rwfdvhzxiunmoe56bs";
    unsigned int want_bits = 0;
    uint8_t calib_ver = RP_HW_PACK_ID_V6;
    bool factory = false;
    bool binary = false;

    int ch = -1;
    while ((ch = getopt(argc, argv, optstring)) != -1) {
        switch (ch) {

            case 'r':
                want_bits |= WANT_READ;
                break;

            case 'w':
                want_bits |= WANT_WRITE;
                break;

            case 'd':
                want_bits |= WANT_DEFAULTS;
                break;

            case '5':
                calib_ver = RP_HW_PACK_ID_V5;
                break;

            case '6':
                calib_ver = RP_HW_PACK_ID_V6;
                break;

            case 'i':
                want_bits |= WANT_INIT;
                break;

            case 'f':
                factory = true;
                break;

            case 'b':
                binary = true;
                break;

            case 'v':
                want_bits |= WANT_VERBOSE;
                break;

            case 'u':
                want_bits |= WANT_PRINT;
                break;

            case 'x':
                want_bits |= WANT_HEX;
                break;

            // Specal mode for 125/122 production script
            case 'z':
                want_bits |= WANT_Z_MODE;
                break;

            case 'n':
                want_bits |= WANT_NEW_FORMAT;
                break;

            case 'm':
                want_bits |= WANT_MODIFY;
                break;

            case 'o':
                want_bits |= WANT_TO_OLD;
                break;

            case 'e':
                want_bits |= WANT_FILTER_ZERO;
                break;

            case 's':
                want_bits |= WANT_PRINT_INFO;
                break;

            case 'h':
                usage();
                exit(EXIT_SUCCESS);
                break;

            default:
                usage();
                exit(EXIT_FAILURE);
        }
    }

    if (want_bits & WANT_WRITE && binary) {
        writeBackup(factory);
    }

    if (want_bits & WANT_READ && binary) {
        readBackup(factory);
    }

    if (want_bits & WANT_PRINT_INFO) {
        if (argc > 2) {
            auto file = argv[argc - 1];
            printBackupInfo(file, want_bits);
        } else {
            exit(EXIT_FAILURE);
        }
    }

    /* Sanity check */
    if ((want_bits & WANT_WRITE) && (want_bits & WANT_DEFAULTS)) {
        fprintf(stderr, "Cannot do both: write and reset factory defaults.\n");
        usage();
        exit(EXIT_FAILURE);
    }

    if ((want_bits & WANT_TO_OLD) && (want_bits != WANT_TO_OLD)) {
        fprintf(stderr, "Flag -o cannot be combined with other flags.\n");
        usage();
        exit(EXIT_FAILURE);
    }

    rp_HPeModels_t model;
    if (rp_HPGetModel(&model) != RP_HP_OK) {
        fprintf(stderr, "ERROR: Unknown model: %d.\n", model);
        exit(EXIT_FAILURE);
    }

    /* Write */
    if (want_bits & WANT_WRITE) {
        ret = WriteCalib(model, factory, want_bits & WANT_NEW_FORMAT, want_bits & WANT_MODIFY);
        if (ret) {
            fprintf(stderr, "ERROR: Write failed!\n");
            return ret;
        }
    }

    /* Reset to factory defaults */
    if (want_bits & WANT_DEFAULTS) {
        ret = rp_CalibrationFactoryReset(want_bits & WANT_NEW_FORMAT);
        if (ret) {
            fprintf(stderr, "ERROR: Factory reset failed!\n");
            return ret;
        }
    }

    if (want_bits & WANT_PRINT) {
        uint8_t* buff = NULL;
        uint16_t size = 0;
        int ret = rp_CalibGetEEPROM(&buff, &size, factory);
        if (ret) {
            fprintf(stderr, "ERROR: Read failed!\n");
            return ret;
        }
        rp_calib_params_t calib;
        ret = rp_CalibConvertEEPROM(buff, size, &calib);
        if (ret) {
            fprintf(stderr, "ERROR: Convert data failed!\n");
            return ret;
        }
        rp_CalibPrint(&calib);
    }

    /* Reset to defaults */
    if (want_bits & WANT_INIT) {
        ret = rp_CalibInit();
        if (ret) {
            fprintf(stderr, "ERROR: Init failed!\n");
            return ret;
        }
        auto fmode = want_bits & WANT_FILTER_ZERO ? rp_calib_filter_mode::RP_HW_CFM_ZERO : rp_calib_filter_mode::RP_HW_CFM_DEFAULT;
        ret = rp_CalibrationReset(factory, want_bits & WANT_NEW_FORMAT, fmode, calib_ver);
        if (ret) {
            fprintf(stderr, "ERROR: Reset failed!\n");
            return ret;
        }
    }

    /* Read */
    if (want_bits & WANT_READ) {
        uint8_t* buff = NULL;
        uint16_t size = 0;

        int ret = rp_CalibGetEEPROM(&buff, &size, factory);

        if (ret) {
            fprintf(stderr, "ERROR: Read failed!\n");
            return ret;
        }
        if (buff[0] < RP_HW_PACK_ID_V5) {
            print_eeprom(model, (rp_eepromWpData_t*)buff, want_bits);
        } else {
            print_eepromUni((rp_eepromUniData_t*)buff, want_bits);
        }
    }

    if (want_bits & WANT_TO_OLD) {
        uint8_t* buff = NULL;
        uint16_t size = 0;

        int ret = rp_CalibGetEEPROM(&buff, &size, false);

        if (ret) {
            fprintf(stderr, "ERROR: Read failed!\n");
            return ret;
        }

        rp_calib_params_t calib;
        ret = rp_CalibConvertEEPROM(buff, size, &calib);
        if (ret) {
            fprintf(stderr, "ERROR: Convert data failed!\n");
            return ret;
        }

        ret = rp_CalibConvertToOld(&calib);
        if (ret) {
            fprintf(stderr, "ERROR: Can't convert data to the old version! (%d)\n", ret);
            return ret;
        }
        ret = rp_CalibrationWriteParamsEx(calib, false);
        if (ret) {
            fprintf(stderr, "ERROR: Write failed!\n");
            return ret;
        }
    }

    return ret;
}
