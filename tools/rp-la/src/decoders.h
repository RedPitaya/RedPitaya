/**
 * @brief The protocol decoders of rp-la: "uart:rx=DIN0,baud=115200" -> the JSON settings of librp-la,
 *        checked here (librp-la exits on an unknown decoder and takes a JSON it can not parse as
 *        nothing set).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_LA_DECODERS_H
#define RP_LA_DECODERS_H

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace latool {

// The values of la_Decoder_t (rp_la.h).
enum class DecoderType { Can = 1, I2c = 2, Spi = 3, Uart = 4 };

struct DecoderSpec {
    DecoderType type = DecoderType::Uart;
    std::string name;      // "uart"
    std::string text;      // as given
    std::string libJson;   // for CLAController::decodeNP; acq_speed = the sample rate
    std::set<int> lines;   // the lines it reads
    std::set<uint8_t> errorAnnotations;  // the annotations that are errors of the protocol
};

// E_PARAM naming the decoder, the key or the value and what it takes.
auto parseDecoder(const std::string& text, double rateHz) -> DecoderSpec;

// For --help and --describe: "uart:rx=LINE,tx=LINE,baud=9600,..." one line per decoder.
auto decoderHelp() -> std::vector<std::string>;
auto decoderNames() -> std::vector<std::string>;

// One decoded item, as librp-la gives it (OutputPacket).
struct Packet {
    std::string line;  // "rx", "mosi", ...
    uint8_t control = 0;
    uint32_t data = 0;
    float bits = 0;
    double startSample = 0;
    double lengthSamples = 0;
};

}  // namespace latool

#endif  // RP_LA_DECODERS_H
