/**
 * @brief Values with units: numbers with SI prefixes, durations, sizes, key=value pairs.
 *
 * The parser uses them for every numeric option and for Type::Duration, Size and KeyValue; a tool
 * may use them for its own text (formatSi).
 *
 *   parseSi("1M") == 1e6, parseSi("500m") == 0.5, parseSi("1MHz", "Hz") == 1e6
 *   parseDuration("500ms") == 0.5 (seconds), parseDuration("5") == 5, parseDuration("inf", true) == inf
 *   parseSize("16k") == 16384 (k = 1024), parseSize("1MiB") == 1048576
 *
 * SI prefixes are case-sensitive as in SI: p n u (or µ) m k M G T; "m" is milli, "M" is mega.
 * A number with an exponent takes no prefix ("1e3k" is wrong). No space between the parts.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_UNITS_H
#define RP_CLI_UNITS_H

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace rp::cli {

// A number, optionally with an SI prefix, optionally followed by `unit` ("1MHz" for unit "Hz").
auto parseSi(std::string_view text, std::string_view unit = {}) -> std::optional<double>;
// Seconds: a number with ns, us (µs), ms, s, min or h; a bare number is seconds; "inf" or
// "infinite" (+inf) only if allowInfinite. Not negative.
auto parseDuration(std::string_view text, bool allowInfinite = false) -> std::optional<double>;
// A whole number, optionally with k/K, M, G (powers of 1024) or KiB, MiB, GiB, optionally followed
// by `unit` ("16ksamples"); "1.5k" = 1536. Not negative.
auto parseSize(std::string_view text, std::string_view unit = {}) -> std::optional<uint64_t>;

// 62500000 -> "62.5M", 0.5 -> "500m", 86400 -> "86.4k", 0 -> "0"; up to 6 significant digits;
// `unit` is appended ("62.5MHz").
auto formatSi(double value, std::string_view unit = {}) -> std::string;
// 0.5 -> "500ms", 90 -> "1.5min", inf -> "inf"
auto formatDuration(double seconds) -> std::string;

// Type::Duration as the tool reads it: Values::get<Duration>("timeout").
struct Duration {
    std::chrono::nanoseconds value{0};
    bool infinite = false;
    auto seconds() const -> double;
};

// Type::KeyValue: "DIO0_P=1" -> {"DIO0_P", "1"}.
struct KeyValue {
    std::string key;
    std::string value;
};

}  // namespace rp::cli

#endif  // RP_CLI_UNITS_H
