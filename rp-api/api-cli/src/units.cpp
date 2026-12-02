/**
 * @brief Values with units.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/units.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>

namespace rp::cli {

namespace {

struct Prefix {
    std::string_view text;
    double factor;
};

constexpr Prefix kSiPrefixes[] = {
    {"p", 1e-12}, {"n", 1e-9}, {"u", 1e-6}, {"\xC2\xB5", 1e-6} /* µ micro sign */, {"\xCE\xBC", 1e-6} /* μ greek mu */,
    {"m", 1e-3},  {"k", 1e3},  {"M", 1e6},  {"G", 1e9},                          {"T", 1e12},
};

constexpr Prefix kTimeUnits[] = {
    {"ns", 1e-9}, {"us", 1e-6}, {"\xC2\xB5s", 1e-6}, {"\xCE\xBCs", 1e-6}, {"ms", 1e-3}, {"s", 1.0}, {"min", 60.0}, {"h", 3600.0},
};

constexpr Prefix kSizeUnits[] = {
    {"k", 1024.0}, {"K", 1024.0}, {"M", 1048576.0}, {"G", 1073741824.0}, {"KiB", 1024.0}, {"MiB", 1048576.0}, {"GiB", 1073741824.0},
};

// The leading number: an optional sign, digits, a point, an exponent. Returns the number and the
// rest; nullopt if there is no number. `exponent`: the number had one.
struct Leading {
    double value;
    std::string_view rest;
    bool exponent;
};

auto leadingNumber(std::string_view s) -> std::optional<Leading> {
    if (s.empty()) {
        return std::nullopt;
    }
    bool negative = false;
    if (s.front() == '+' || s.front() == '-') {
        negative = s.front() == '-';
        s.remove_prefix(1);
    }
    if (s.empty() || !(std::isdigit(static_cast<unsigned char>(s.front())) || s.front() == '.')) {
        return std::nullopt;  // also "--5", "+-5", "inf", "nan"
    }
    double v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v, std::chars_format::general);
    if (r.ec != std::errc() || !std::isfinite(v)) {
        return std::nullopt;
    }
    const std::string_view number(s.data(), static_cast<size_t>(r.ptr - s.data()));
    const bool exponent = number.find_first_of("eE") != std::string_view::npos;
    return Leading{negative ? -v : v, std::string_view(r.ptr, static_cast<size_t>(s.data() + s.size() - r.ptr)), exponent};
}

// The rest after the number: [one of `table`] [unit]; factor 1 if no entry of the table.
auto suffix(std::string_view rest, const Prefix* table, size_t count, std::string_view unit, bool exponent) -> std::optional<double> {
    if (rest.empty() || (!unit.empty() && rest == unit)) {
        return 1.0;
    }
    if (exponent) {
        return std::nullopt;  // "1e3k": one way of scaling at a time
    }
    for (size_t i = 0; i < count; ++i) {
        const auto& p = table[i];
        if (rest.substr(0, p.text.size()) == p.text) {
            const std::string_view after = rest.substr(p.text.size());
            if (after.empty() || (!unit.empty() && after == unit)) {
                return p.factor;
            }
        }
    }
    return std::nullopt;
}

auto trimZeros(std::string s) -> std::string {
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') {
            s.pop_back();
        }
        if (!s.empty() && s.back() == '.') {
            s.pop_back();
        }
    }
    return s;
}

// Up to 6 significant digits, no exponent, no trailing zeros.
auto shortNumber(double v) -> std::string {
    char buf[64];
    const double a = std::fabs(v);
    const int digits = a >= 100 ? 3 : (a >= 10 ? 4 : 5);  // 6 significant digits for 1 <= a < 1000
    std::snprintf(buf, sizeof(buf), "%.*f", digits, v);
    return trimZeros(buf);
}

}  // namespace

auto parseSi(std::string_view text, std::string_view unit) -> std::optional<double> {
    const auto lead = leadingNumber(text);
    if (!lead) {
        return std::nullopt;
    }
    const auto factor = suffix(lead->rest, kSiPrefixes, std::size(kSiPrefixes), unit, lead->exponent);
    if (!factor) {
        return std::nullopt;
    }
    const double v = lead->value * *factor;
    return std::isfinite(v) ? std::optional<double>(v) : std::nullopt;
}

auto parseDuration(std::string_view text, bool allowInfinite) -> std::optional<double> {
    if (text == "inf" || text == "infinite") {
        return allowInfinite ? std::optional<double>(std::numeric_limits<double>::infinity()) : std::nullopt;
    }
    const auto lead = leadingNumber(text);
    if (!lead || lead->value < 0) {
        return std::nullopt;
    }
    if (lead->rest.empty()) {
        return lead->value;  // seconds
    }
    for (const auto& u : kTimeUnits) {
        if (lead->rest == u.text) {
            const double v = lead->value * u.factor;
            return std::isfinite(v) ? std::optional<double>(v) : std::nullopt;
        }
    }
    return std::nullopt;
}

auto parseSize(std::string_view text, std::string_view unit) -> std::optional<uint64_t> {
    const auto lead = leadingNumber(text);
    if (!lead || lead->value < 0) {
        return std::nullopt;
    }
    const auto factor = suffix(lead->rest, kSizeUnits, std::size(kSizeUnits), unit, lead->exponent);
    if (!factor) {
        return std::nullopt;
    }
    const double v = lead->value * *factor;
    if (v != std::floor(v) || v > 18446744073709549568.0) {  // whole, and fits (the largest double below 2^64)
        return std::nullopt;
    }
    return static_cast<uint64_t>(v);
}

auto formatSi(double value, std::string_view unit) -> std::string {
    if (!std::isfinite(value)) {
        return value > 0 ? "inf" : (value < 0 ? "-inf" : "nan");
    }
    const double a = std::fabs(value);
    if (a == 0) {
        return "0" + std::string(unit);
    }
    static constexpr struct {
        double factor;
        const char* prefix;
    } kSteps[] = {{1e12, "T"}, {1e9, "G"}, {1e6, "M"}, {1e3, "k"}, {1, ""}, {1e-3, "m"}, {1e-6, "u"}, {1e-9, "n"}, {1e-12, "p"}};
    for (const auto& s : kSteps) {
        if (a >= s.factor * 0.9999995) {
            return shortNumber(value / s.factor) + s.prefix + std::string(unit);
        }
    }
    return shortNumber(value / 1e-12) + "p" + std::string(unit);
}

auto formatDuration(double seconds) -> std::string {
    if (std::isinf(seconds)) {
        return "inf";
    }
    if (seconds >= 3600 && std::fmod(seconds, 360) == 0) {
        return shortNumber(seconds / 3600) + "h";
    }
    if (seconds >= 60 && std::fmod(seconds, 6) == 0) {
        return shortNumber(seconds / 60) + "min";
    }
    return formatSi(seconds, "s");
}

auto Duration::seconds() const -> double {
    return infinite ? std::numeric_limits<double>::infinity() : std::chrono::duration<double>(value).count();
}

}  // namespace rp::cli
