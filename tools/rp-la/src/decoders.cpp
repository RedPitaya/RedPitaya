/**
 * @brief The protocol decoders of rp-la: the keys of the tool and the settings of librp-la.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "decoders.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <optional>

#include "rle.h"
#include "rp-cli/error.h"

namespace latool {

namespace {

using rp::cli::Exit;
using rp::cli::Json;

// How a key of the tool becomes a setting of librp-la.
struct Key {
    std::string key;     // of the tool
    std::string lib;     // of librp-la
    enum class Kind { Line, UInt, Float, Choice } kind = Kind::UInt;
    std::string def;     // default, as the tool takes it ("" = not set: None for a line)
    double min = 0;
    double max = 0;
    std::vector<std::pair<std::string, std::string>> choices;  // tool value -> librp-la name
    std::string help;
};

struct Decoder {
    DecoderType type;
    std::string name;
    std::vector<Key> keys;
    std::vector<std::vector<std::string>> needLines;  // one of every group
    std::set<uint8_t> errors;
};

auto table() -> const std::vector<Decoder>& {
    using K = Key::Kind;
    const std::vector<std::pair<std::string, std::string>> invert = {{"no", "No"}, {"yes", "Yes"}};
    static const std::vector<Decoder> t = {
        {DecoderType::Uart,
         "uart",
         {
             {"rx", "rx", K::Line, "", 0, 0, {}, "receive line"},
             {"tx", "tx", K::Line, "", 0, 0, {}, "transmit line"},
             {"baud", "baudrate", K::UInt, "9600", 1, 100e6, {}, "bits per second"},
             {"bits", "num_data_bits", K::Choice, "8", 0, 0, {{"5", "Bits5"}, {"6", "Bits6"}, {"7", "Bits7"}, {"8", "Bits8"}, {"9", "Bits9"}}, "data bits"},
             {"parity", "parity", K::Choice, "none", 0, 0, {{"none", "None"}, {"even", "Even"}, {"odd", "Odd"}, {"zero", "Always_0"}, {"one", "Always_1"}}, "parity bit"},
             {"stop", "num_stop_bits", K::Choice, "1", 0, 0, {{"0", "Stop_Bit_No"}, {"0.5", "Stop_Bit_05"}, {"1", "Stop_Bit_10"}, {"1.5", "Stop_Bit_15"}, {"2", "Stop_Bit_20"}}, "stop bits"},
             {"order", "bitOrder", K::Choice, "lsb", 0, 0, {{"lsb", "LsbFirst"}, {"msb", "MsbFirst"}}, "bit order"},
             {"invert", "invert", K::Choice, "no", 0, 0, invert, "inverted lines"},
         },
         {{"rx", "tx"}},
         {0, 1, 2}},  // PARITY_ERR, START_BIT_ERR, STOP_BIT_ERR
        {DecoderType::Spi,
         "spi",
         {
             {"clk", "clk", K::Line, "", 0, 0, {}, "clock line"},
             {"mosi", "mosi", K::Line, "", 0, 0, {}, "data from the master"},
             {"miso", "miso", K::Line, "", 0, 0, {}, "data from the slave"},
             {"cs", "cs", K::Line, "", 0, 0, {}, "chip select line (none: every clock counts)"},
             {"cpol", "cpol", K::UInt, "0", 0, 1, {}, "clock polarity"},
             {"cpha", "cpha", K::UInt, "0", 0, 1, {}, "clock phase"},
             {"bits", "word_size", K::UInt, "8", 1, 32, {}, "bits per word"},
             {"cs_active", "cs_polarity", K::Choice, "low", 0, 0, {{"low", "ActiveLow"}, {"high", "ActiveHigh"}}, "chip select level"},
             {"order", "bit_order", K::Choice, "msb", 0, 0, {{"msb", "MsbFirst"}, {"lsb", "LsbFirst"}}, "bit order"},
             {"invert", "invert_bit", K::Choice, "no", 0, 0, invert, "inverted data"},
         },
         {{"clk"}, {"mosi", "miso"}},
         {}},
        {DecoderType::I2c,
         "i2c",
         {
             {"scl", "scl", K::Line, "", 0, 0, {}, "clock line"},
             {"sda", "sda", K::Line, "", 0, 0, {}, "data line"},
             {"address", "address_format", K::Choice, "shifted", 0, 0, {{"shifted", "Shifted"}, {"unshifted", "Unshifted"}}, "7 bit address with or without the R/W bit"},
             {"invert", "invert_bit", K::Choice, "no", 0, 0, invert, "inverted lines"},
         },
         {{"scl"}, {"sda"}},
         {}},
        {DecoderType::Can,
         "can",
         {
             {"rx", "rx", K::Line, "", 0, 0, {}, "bus line"},
             {"bitrate", "nominal_bitrate", K::UInt, "1000000", 1000, 10e6, {}, "nominal bit rate"},
             {"fd_bitrate", "fast_bitrate", K::UInt, "2000000", 1000, 20e6, {}, "data bit rate of CAN FD"},
             {"sample_point", "sample_point", K::Float, "87.5", 1, 99, {}, "sample point, % of the bit"},
             {"invert", "invert_bit", K::Choice, "no", 0, 0, invert, "inverted line"},
         },
         {{"rx"}},
         {15, 16, 17, 18, 22}},  // ERROR_3, WARNING_1..3, STUFF_BIT_ERROR
    };
    return t;
}

[[noreturn]] auto bad(const std::string& message, const std::string& text, const std::string& remedy) -> void {
    Json d = Json::object();
    d["option"] = "decode";
    d["value"] = text;
    throw rp::cli::CliError(rp::cli::Error{Exit::Param, message, remedy, d});
}

auto keyList(const Decoder& d) -> std::string {
    std::string s;
    for (const auto& k : d.keys) {
        s += (s.empty() ? "" : ", ") + k.key;
    }
    return s;
}

auto quoted(const std::string& s) -> std::string {
    return "\"" + s + "\"";
}

}  // namespace

auto decoderNames() -> std::vector<std::string> {
    std::vector<std::string> n;
    for (const auto& d : table()) {
        n.push_back(d.name);
    }
    return n;
}

auto decoderHelp() -> std::vector<std::string> {
    std::vector<std::string> lines;
    for (const auto& d : table()) {
        std::string s = d.name + ":";
        bool first = true;
        for (const auto& k : d.keys) {
            s += first ? "" : ",";
            first = false;
            s += k.key + "=";
            if (k.kind == Key::Kind::Line) {
                s += "LINE";
            } else if (k.kind == Key::Kind::Choice) {
                std::string c;
                for (const auto& [v, lib] : k.choices) {
                    c += (c.empty() ? "" : "|") + v;
                }
                s += c;
            } else {
                s += k.def;
            }
        }
        lines.push_back(s);
    }
    return lines;
}

auto parseDecoder(const std::string& text, double rateHz) -> DecoderSpec {
    const auto colon = text.find(':');
    const std::string name = text.substr(0, colon);
    const Decoder* dec = nullptr;
    for (const auto& d : table()) {
        if (d.name == name) {
            dec = &d;
        }
    }
    if (dec == nullptr) {
        std::string names;
        for (const auto& n : decoderNames()) {
            names += (names.empty() ? "" : ", ") + n;
        }
        bad("--decode " + text + ": no decoder '" + name + "'", text, "one of " + names + ", e.g. uart:rx=DIN0,baud=115200");
    }
    std::map<std::string, std::string> given;
    if (colon != std::string::npos) {
        std::string rest = text.substr(colon + 1);
        size_t pos = 0;
        while (pos <= rest.size()) {
            const auto comma = rest.find(',', pos);
            const std::string item = rest.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            pos = comma == std::string::npos ? rest.size() + 1 : comma + 1;
            if (item.empty()) {
                continue;
            }
            const auto eq = item.find('=');
            const std::string key = item.substr(0, eq);
            const std::string value = eq == std::string::npos ? std::string() : item.substr(eq + 1);
            bool known = false;
            for (const auto& k : dec->keys) {
                known = known || k.key == key;
            }
            if (!known) {
                bad("--decode " + text + ": " + name + " has no key '" + key + "'", text, "the keys of " + name + ": " + keyList(*dec));
            }
            if (eq == std::string::npos || value.empty()) {
                bad("--decode " + text + ": '" + key + "' has no value", text, "write " + key + "=VALUE");
            }
            if (given.count(key) != 0) {
                bad("--decode " + text + ": '" + key + "' is given twice", text, "give it once");
            }
            given[key] = value;
        }
    }

    DecoderSpec spec;
    spec.type = dec->type;
    spec.name = dec->name;
    spec.text = text;
    spec.errorAnnotations = dec->errors;
    std::string json = "{";
    const auto add = [&](const std::string& k, const std::string& v) { json += (json.size() > 1 ? "," : "") + quoted(k) + ":" + v; };
    for (const auto& k : dec->keys) {
        const auto it = given.find(k.key);
        const std::string value = it != given.end() ? it->second : k.def;
        switch (k.kind) {
            case Key::Kind::Line: {
                if (value.empty()) {
                    add(k.lib, quoted("None"));
                    break;
                }
                const auto line = lineIndex(value);
                if (!line) {
                    bad("--decode " + text + ": " + k.key + "=" + value + " is not a line", text, "DIN0..DIN7 (or DIO0_P..DIO7_P)");
                }
                for (const auto& [other, otherValue] : given) {
                    const Key* ok = nullptr;
                    for (const auto& kk : dec->keys) {
                        if (kk.key == other) {
                            ok = &kk;
                        }
                    }
                    if (other != k.key && ok->kind == Key::Kind::Line && lineIndex(otherValue) == line) {
                        bad("--decode " + text + ": " + k.key + " and " + other + " are both " + lineName(*line), text, "give every signal its own line");
                    }
                }
                spec.lines.insert(*line);
                add(k.lib, quoted(lineName(*line)));
                break;
            }
            case Key::Kind::UInt:
            case Key::Kind::Float: {
                char* end = nullptr;
                const double v = std::strtod(value.c_str(), &end);
                const bool whole = k.kind == Key::Kind::Float || std::floor(v) == v;
                if (end == value.c_str() || *end != '\0' || !std::isfinite(v) || !whole || v < k.min || v > k.max) {
                    char range[80];
                    std::snprintf(range, sizeof(range), "%g..%g", k.min, k.max);
                    bad("--decode " + text + ": " + k.key + "=" + value + " is not " + (k.kind == Key::Kind::UInt ? "a whole number " : "a number ") + range, text,
                        k.key + " takes " + range + " (" + k.help + ")");
                }
                char num[40];
                std::snprintf(num, sizeof(num), k.kind == Key::Kind::UInt ? "%.0f" : "%.9g", v);
                add(k.lib, num);
                break;
            }
            case Key::Kind::Choice: {
                std::string lib;
                std::string list;
                for (const auto& [v, l] : k.choices) {
                    list += (list.empty() ? "" : ", ") + v;
                    if (v == value) {
                        lib = l;
                    }
                }
                if (lib.empty()) {
                    bad("--decode " + text + ": " + k.key + "=" + value + " is not one of " + list, text, k.key + " takes " + list + " (" + k.help + ")");
                }
                add(k.lib, quoted(lib));
                break;
            }
        }
    }
    for (const auto& group : dec->needLines) {
        bool any = false;
        std::string names;
        for (const auto& g : group) {
            any = any || given.count(g) != 0;
            names += (names.empty() ? "" : " or ") + g;
        }
        if (!any) {
            bad("--decode " + text + ": " + name + " needs " + names, text, "e.g. " + decoderHelp()[static_cast<size_t>(&*dec - &table()[0])]);
        }
    }
    char speed[40];
    std::snprintf(speed, sizeof(speed), "%.0f", std::round(rateHz));
    add("acq_speed", speed);
    spec.libJson = json + "}";
    return spec;
}

}  // namespace latool
