/**
 * @brief I2C protocol of the QSPI eMMC module (E3), firmware 1.0, 1.1 and 1.2.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "e3_protocol.h"

#include <cstdlib>

namespace {

// Firmware 1.1 keeps up to three unread replies and gives them in a fixed order before the
// status; 1.2 keeps one
constexpr int MAX_READS = 4;

}  // namespace

E3Reply e3ReplyType(const E3Frame& frame) {
    if (frame[0] != 0xE3)
        return E3Reply::Unknown;
    switch (frame[1]) {
        case 0xAD:
            return E3Reply::Status;
        case 0x33:
            return E3Reply::Ack;
        case 0xC0:
            return E3Reply::HwVersion;
        case 0xC1:
            return E3Reply::FwVersion;
        default:
            return E3Reply::Unknown;
    }
}

std::string e3StateName(uint8_t state) {
    static const char* const names[] = {"PWR_OFF", "PWR_UP", "PWR_ON", "PWR_DWN", "PWR_DWN_RST", "PWR_RST", "PWR_FAIL"};
    return state <= PWR_FAIL ? names[state] : "";
}

std::string e3ErrName(uint8_t code) {
    static const char* const names[] = {"E3_OK", "E3_NOK", "E3_ERR"};
    return code <= E3_ERR ? names[code] : "";
}

std::optional<uint8_t> e3ParseByte(const std::string& text) {
    if (text.empty() || text.find_first_not_of("0123456789abcdefABCDEFxX") != std::string::npos)
        return std::nullopt;
    char* end = nullptr;
    const unsigned long value = strtoul(text.c_str(), &end, 16);
    if (*end != '\0' || value > 0xFF)
        return std::nullopt;
    return static_cast<uint8_t>(value);
}

std::optional<uint8_t> e3ParseCommand(const std::string& text) {
    for (uint8_t state = PWR_OFF; state <= PWR_DWN_RST; state++) {
        if (text == e3StateName(state))
            return state;
    }
    if (text == "HW_VER")
        return E3_CMD_HW_VER;
    if (text == "FW_VER")
        return E3_CMD_FW_VER;
    if (text == "WDT")
        return E3_CMD_WDT;
    if (text == "VERB")
        return E3_CMD_VERB;
    return e3ParseByte(text);
}

bool e3Send(E3Io& io, uint8_t hwId, uint8_t cmd) {
    return io.write({0xE3, 0xAD, hwId, cmd});
}

std::optional<E3Frame> e3ReadStatus(E3Io& io) {
    E3Frame frame;
    for (int i = 0; i < MAX_READS; i++) {
        if (!io.read(frame))
            return std::nullopt;
        if (e3ReplyType(frame) == E3Reply::Status)
            return frame;
    }
    return std::nullopt;
}

std::optional<uint8_t> e3Command(E3Io& io, uint8_t hwId, uint8_t cmd) {
    if (!e3Send(io, hwId, cmd))
        return std::nullopt;
    E3Frame frame;
    for (int i = 0; i < MAX_READS; i++) {
        if (!io.read(frame))
            return std::nullopt;
        if (e3ReplyType(frame) == E3Reply::Ack)
            return frame[3];
    }
    return std::nullopt;
}

std::optional<E3FwVersion> e3FirmwareVersion(E3Io& io, uint8_t hwId) {
    // The reply of 1.1 (E3 AD 01 01) is also the status PWR_UP: only when it comes every time and
    // no 0xE3C1 does. A request is safe to repeat. A module of another hw_id ignores it and goes
    // on with the status.
    int v11 = 0;
    for (int i = 0; i < MAX_READS; i++) {
        E3Frame frame;
        if (!e3Send(io, hwId, E3_CMD_FW_VER) || !io.read(frame))
            return std::nullopt;
        const E3Reply type = e3ReplyType(frame);
        if (type == E3Reply::FwVersion)
            return E3FwVersion{frame[2], frame[3]};
        if (type == E3Reply::Ack && frame[3] == E3_ERR)
            return E3FwVersion{1, 0};
        if (type == E3Reply::Status && frame[2] == 1 && frame[3] == 1 && hwId == 1 && ++v11 == 3)
            return E3FwVersion{1, 1};
    }
    return std::nullopt;
}

std::optional<uint8_t> e3HardwareVersion(E3Io& io, uint8_t hwId) {
    for (int i = 0; i < MAX_READS; i++) {
        E3Frame frame;
        if (!e3Send(io, hwId, E3_CMD_HW_VER) || !io.read(frame))
            return std::nullopt;
        const E3Reply type = e3ReplyType(frame);
        // 1.1: E3 AD <HW_ID> 00. As a status it would be PWR_OFF, nobody can read that one
        if (type == E3Reply::HwVersion || (type == E3Reply::Status && frame[2] == hwId && frame[3] == PWR_OFF))
            return frame[2];
        if (type == E3Reply::Ack && frame[3] == E3_ERR)
            return std::nullopt;
    }
    return std::nullopt;
}
