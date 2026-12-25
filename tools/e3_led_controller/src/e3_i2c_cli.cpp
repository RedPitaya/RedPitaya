/**
 * @brief Command line of e3_i2c_controller.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "e3_i2c_cli.h"

#include <cstdlib>

namespace {

int usage(FILE* err) {
    fputs(
        "Usage: e3_i2c_controller -w hw_id Value [-v]\n"
        "Usage: e3_i2c_controller -we hw_id Value [-v]\n"
        "Usage: e3_i2c_controller -wd Value [-v]\n"
        "Usage: e3_i2c_controller -wde Value [-v]\n"
        "Usage: e3_i2c_controller -r [-v]\n"
        "Usage: e3_i2c_controller -i\n"
        "\t\t-w    Writes a value to the device at the address: 0x10. The reply is not read.\n"
        "\t\t-wd   As -w. HW version is determined automatically.\n"
        "\t\t-we   Writes a value to the device at the address: 0x10 and checks its reply.\n"
        "\t\t      Tool return 0 - accepted (E3_OK), 1 - not allowed (E3_NOK), 2 - unknown command (E3_ERR), 3 - no reply.\n"
        "\t\t-wde  As -we. HW version is determined automatically.\n"
        "\t\t-r    Reads a value from a device.\n"
        "\t\t-i    Prints the firmware version, the HW version and the power state.\n"
        "\t\t-v    Decodes the received values.\n"
        "Parameters:\n"
        "    hw_id = Expansion board version. The value must be in HEX format. (For example 0x01)\n"
        "    Value = Value in HEX format or in string format. (For example 0x01 or PWR_OFF)\n"
        "\nValue:\n"
        "\t\tPWR_OFF = 0x00. Refused by the module (E3_NOK).\n"
        "\t\tPWR_UP = 0x01.\n"
        "\t\tPWR_ON = 0x02.\n"
        "\t\tPWR_DWN = 0x03.\n"
        "\t\tPWR_DWN_RST = 0x04.\n"
        "\t\tHW_VER = 0xFC. Prints the HW version, with -we or -wde. Firmware 1.1 or higher.\n"
        "\t\tFW_VER = 0xFD. Prints the firmware version, with -we or -wde.\n"
        "\t\tWDT = 0xFE. Switches the watchdog check off or on. Firmware 1.1 or higher.\n"
        "\t\tVERB = 0xFF. Switches the verbose output of the module off or on.\n"
        "\nThe reply to a command is given once, to the first read after it. The service\n"
        "redpitaya_e3_controller reads the module every second: use -we or -wde, not -w and then -r.\n"
        "\nExamples:\n"
        "\t\te3_i2c_controller -w 0x01 PWR_UP\n"
        "\t\te3_i2c_controller -w 0x1 0x2\n"
        "\t\te3_i2c_controller -we 0x1 0x2\n"
        "\t\te3_i2c_controller -wd 0x2\n"
        "\t\te3_i2c_controller -wd PWR_UP\n"
        "\t\te3_i2c_controller -wde 0x2\n"
        "\t\te3_i2c_controller -wde FW_VER\n"
        "\t\te3_i2c_controller -i\n"
        "\t\te3_i2c_controller -r -v\n"
        "\t\te3_i2c_controller -r\n",
        err);
    return EXIT_FAILURE;
}

int noReply(FILE* err) {
    fprintf(err, "Error. No reply to the command: no module, another hw_id, or the reply was read by another program\n");
    return E3_EXIT_NO_REPLY;
}

int writeChecked(E3Io& io, uint8_t hwId, uint8_t cmd, bool verb, FILE* out, FILE* err) {
    if (cmd == E3_CMD_FW_VER) {
        auto version = e3FirmwareVersion(io, hwId);
        if (!version)
            return noReply(err);
        fprintf(out, "%u.%u\n", version->major, version->minor);
        return E3_OK;
    }
    if (cmd == E3_CMD_HW_VER) {
        if (auto version = e3HardwareVersion(io, hwId)) {
            fprintf(out, "0x%02X\n", *version);
            return E3_OK;
        }
        auto fw = e3FirmwareVersion(io, hwId);
        if (!fw)
            return noReply(err);
        fprintf(err, "Error. Firmware %u.%u does not give the HW version\n", fw->major, fw->minor);
        return E3_ERR;
    }

    auto code = e3Command(io, hwId, cmd);
    if (!code)
        return noReply(err);
    if (verb) {
        fprintf(err, "Error code = 0x%02X (%s)\n", *code, e3ErrName(*code).c_str());
        if (*code == E3_NOK) {
            const bool stateChange = cmd >= PWR_UP && cmd <= PWR_DWN_RST;
            fprintf(err, stateChange ? "The command is not allowed in the current state\n" : "The module never allows this command: it would cut the power without a shutdown\n");
        }
        if (*code == E3_OK && (cmd == E3_CMD_WDT || cmd == E3_CMD_VERB))
            fprintf(err, "Switched over. The module does not tell whether it is on or off now\n");
    }
    return *code;
}

int readReply(E3Io& io, bool verb, FILE* out, FILE* err) {
    E3Frame data;
    if (!io.read(data)) {
        fprintf(err, "Error get data from i2c device\n");
        return EXIT_FAILURE;
    }
    if (!verb) {
        fprintf(out, "%02X%02X%02X%02X\n", data[0], data[1], data[2], data[3]);
        return EXIT_SUCCESS;
    }
    if (data[0] != 0xE3) {
        fprintf(err, "Error. Wrong data header 0x%02X. Must be 0xE3\n", data[0]);
        return EXIT_FAILURE;
    }
    switch (e3ReplyType(data)) {
        case E3Reply::Status:
            fprintf(err, "HW ID = 0x%02x\n", data[2]);
            fprintf(err, "Data = 0x%02x - %s\n", data[3], e3StateName(data[3]).c_str());
            return EXIT_SUCCESS;
        case E3Reply::Ack:
            fprintf(err, "HW ID = 0x%02X\n", data[2]);
            fprintf(err, "Error code = 0x%02X (%s)\n", data[3], e3ErrName(data[3]).c_str());
            return EXIT_SUCCESS;
        case E3Reply::HwVersion:
            fprintf(err, "HW version = 0x%02X\n", data[2]);
            return EXIT_SUCCESS;
        case E3Reply::FwVersion:
            fprintf(err, "FW version = %u.%u\n", data[2], data[3]);
            return EXIT_SUCCESS;
        default:
            fprintf(err, "Error. Wrong data type 0x%02X.\n", data[1]);
            return EXIT_FAILURE;
    }
}

int info(E3Io& io, FILE* out, FILE* err) {
    auto status = e3ReadStatus(io);
    if (!status) {
        fprintf(err, "Error get data from i2c device\n");
        return EXIT_FAILURE;
    }
    const uint8_t hwId = (*status)[2];
    auto fw = e3FirmwareVersion(io, hwId);
    auto hw = e3HardwareVersion(io, hwId);
    // read again: on 1.1 the first one could be an unread version reply
    status = e3ReadStatus(io);
    if (!fw || !status) {
        fprintf(err, "Error. The module does not answer the version request\n");
        return EXIT_FAILURE;
    }
    fprintf(out, "FW version = %u.%u\n", fw->major, fw->minor);
    fprintf(out, "HW version = 0x%02X\n", hw.value_or(hwId));
    fprintf(out, "State = 0x%02X (%s)\n", (*status)[3], e3StateName((*status)[3]).c_str());
    return EXIT_SUCCESS;
}

}  // namespace

int e3Cli(const std::vector<std::string>& args, E3Io& io, FILE* out, FILE* err) {
    if (args.empty())
        return usage(err);
    const std::string& mode = args[0];

    if (mode == "-r")
        return readReply(io, args.size() > 1 && args[1] == "-v", out, err);
    if (mode == "-i")
        return info(io, out, err);

    const bool detect = mode == "-wd" || mode == "-wde";
    const bool check = mode == "-we" || mode == "-wde";
    if (!detect && !check && mode != "-w")
        return usage(err);

    const size_t valueArg = detect ? 1 : 2;
    if (args.size() <= valueArg)
        return usage(err);
    const auto cmd = e3ParseCommand(args[valueArg]);
    auto hwId = detect ? std::optional<uint8_t>(0) : e3ParseByte(args[1]);
    if (!cmd || !hwId)
        return usage(err);
    const bool verb = args.size() > valueArg + 1 && args[valueArg + 1] == "-v";

    if (detect) {
        auto status = e3ReadStatus(io);
        if (!status) {
            fprintf(err, "Error get data from i2c device\n");
            return check ? E3_EXIT_NO_REPLY : EXIT_FAILURE;
        }
        hwId = (*status)[2];
    }
    if (check)
        return writeChecked(io, *hwId, *cmd, verb, out, err);
    return e3Send(io, *hwId, *cmd) ? EXIT_SUCCESS : EXIT_FAILURE;
}
