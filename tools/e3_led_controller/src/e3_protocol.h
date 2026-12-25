/**
 * @brief I2C protocol of the QSPI eMMC module (E3), firmware 1.0, 1.1 and 1.2.
 *
 * A command is E3 AD <HW_ID> <CMD>, a reply is 4 bytes in a separate transaction. The first two
 * bytes of the reply give its type. Firmware 1.1 answers the version requests with the header of
 * the status, 1.0 does not know them.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef E3_PROTOCOL_H
#define E3_PROTOCOL_H

#include <array>
#include <cstdint>
#include <optional>
#include <string>

enum RP_PWR_state { PWR_OFF, PWR_UP, PWR_ON, PWR_DWN, PWR_DWN_RST, PWR_RST, PWR_FAIL };
enum E3_Err { E3_OK, E3_NOK, E3_ERR };

constexpr uint8_t E3_CMD_HW_VER = 0xFC;
constexpr uint8_t E3_CMD_FW_VER = 0xFD;
constexpr uint8_t E3_CMD_WDT = 0xFE;
constexpr uint8_t E3_CMD_VERB = 0xFF;

using E3Frame = std::array<uint8_t, 4>;

enum class E3Reply { Status, Ack, HwVersion, FwVersion, Unknown };

// The module on the bus; the unit tests replace it with a simulated one
class E3Io {
   public:
    virtual ~E3Io() = default;
    virtual bool write(const E3Frame& frame) = 0;
    virtual bool read(E3Frame& frame) = 0;
};

struct E3FwVersion {
    uint8_t major = 0;
    uint8_t minor = 0;
};

E3Reply e3ReplyType(const E3Frame& frame);

// Names of the power states and of the acknowledge codes, "" for an unknown value
std::string e3StateName(uint8_t state);
std::string e3ErrName(uint8_t code);

// Command from its name (PWR_OFF ... PWR_DWN_RST, HW_VER, FW_VER, WDT, VERB) or a hex number
std::optional<uint8_t> e3ParseCommand(const std::string& text);
// Hex number of one byte, 0x is optional; nothing for a longer number or other characters
std::optional<uint8_t> e3ParseByte(const std::string& text);

bool e3Send(E3Io& io, uint8_t hwId, uint8_t cmd);

// The status, replies left by an earlier command are dropped
std::optional<E3Frame> e3ReadStatus(E3Io& io);
// Sends a command and reads its acknowledge; nothing when the module gave none
std::optional<uint8_t> e3Command(E3Io& io, uint8_t hwId, uint8_t cmd);
// Nothing when the firmware can not be told; 1.0 has no version request and is known by that
std::optional<E3FwVersion> e3FirmwareVersion(E3Io& io, uint8_t hwId);
// Nothing on firmware 1.0, which has no such request
std::optional<uint8_t> e3HardwareVersion(E3Io& io, uint8_t hwId);

#endif  // E3_PROTOCOL_H
