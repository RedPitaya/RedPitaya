/**
 * @brief Minimal JSON value and serializer for the console tools.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/json.h"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace rp::cli {

namespace {

auto typeName(Json::Type type) -> const char* {
    switch (type) {
        case Json::Type::Null:
            return "null";
        case Json::Type::Bool:
            return "bool";
        case Json::Type::Int:
            return "int";
        case Json::Type::UInt:
            return "uint";
        case Json::Type::Double:
            return "double";
        case Json::Type::String:
            return "string";
        case Json::Type::Array:
            return "array";
        case Json::Type::Object:
            return "object";
    }
    return "unknown";
}

[[noreturn]] auto typeMismatch(Json::Type expected, Json::Type actual) -> void {
    throw std::logic_error(std::string("JSON: expected ") + typeName(expected) + ", got " + typeName(actual));
}

constexpr const char* kReplacementChar = "\xEF\xBF\xBD";  // U+FFFD in UTF-8

struct Utf8Scan {
    bool valid;     // a complete well-formed sequence
    size_t length;  // bytes to consume: the sequence, or the maximal ill-formed subpart
};

// Scans the UTF-8 sequence at s[i] by Unicode table 3-7 (well-formed byte sequences).
// An ill-formed sequence is reported with its maximal subpart (the longest prefix that could still
// start a well-formed sequence), which is replaced by one U+FFFD, as the Unicode standard recommends:
// "E2 82 7A" -> U+FFFD 'z', "ED A0 80" (surrogate) -> three U+FFFD.
auto scanUtf8(std::string_view s, size_t i) -> Utf8Scan {
    const auto byte = [&](size_t k) -> unsigned {
        return static_cast<unsigned char>(s[k]);
    };
    const unsigned b0 = byte(i);
    if (b0 < 0x80) {
        return {true, 1};
    }
    size_t need = 0;  // continuation bytes
    unsigned lo = 0x80;
    unsigned hi = 0xBF;  // range of the first continuation byte
    if (b0 >= 0xC2 && b0 <= 0xDF) {
        need = 1;
    } else if (b0 == 0xE0) {
        need = 2;
        lo = 0xA0;  // no overlong forms
    } else if ((b0 >= 0xE1 && b0 <= 0xEC) || b0 == 0xEE || b0 == 0xEF) {
        need = 2;
    } else if (b0 == 0xED) {
        need = 2;
        hi = 0x9F;  // no UTF-16 surrogates
    } else if (b0 == 0xF0) {
        need = 3;
        lo = 0x90;  // no overlong forms
    } else if (b0 >= 0xF1 && b0 <= 0xF3) {
        need = 3;
    } else if (b0 == 0xF4) {
        need = 3;
        hi = 0x8F;  // not above U+10FFFF
    } else {
        return {false, 1};  // 80..C1, F5..FF never start a sequence
    }
    size_t k = 1;
    for (; k <= need; ++k) {
        if (i + k >= s.size()) {
            return {false, k};
        }
        const unsigned b = byte(i + k);
        const unsigned low = k == 1 ? lo : 0x80;
        const unsigned high = k == 1 ? hi : 0xBF;
        if (b < low || b > high) {
            return {false, k};
        }
    }
    return {true, k};
}

auto writeString(std::string& out, std::string_view s) -> void {
    static const char* const kHex = "0123456789abcdef";
    out += '"';
    size_t i = 0;
    while (i < s.size()) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c >= 0x80) {
            const auto scan = scanUtf8(s, i);
            if (scan.valid) {
                out.append(s.substr(i, scan.length));
            } else {
                out += kReplacementChar;
            }
            i += scan.length;
            continue;
        }
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out += kHex[c >> 4];
                    out += kHex[c & 0x0F];
                } else {
                    out += static_cast<char>(c);
                }
        }
        ++i;
    }
    out += '"';
}

template <typename T>
auto writeNumber(std::string& out, T value) -> void {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    out.append(buffer, result.ptr);
}

auto writeDouble(std::string& out, double value) -> void {
    if (!std::isfinite(value)) {
        out += "null";
        return;
    }
    // Shortest round-trip digits; positional notation in the JavaScript range (1e-6 <= |v| < 1e21),
    // so 125000000.0 prints as 125000000 and not as 1.25e+08.
    const double magnitude = std::fabs(value);
    const auto format = (magnitude == 0.0 || (magnitude >= 1e-6 && magnitude < 1e21)) ? std::chars_format::fixed : std::chars_format::scientific;
    char buffer[400];  // fixed notation of values below 1e21 needs at most ~350 characters
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, format);
    out.append(buffer, result.ptr);
}

auto newline(std::string& out, JsonStyle style, int depth) -> void {
    if (style == JsonStyle::Pretty) {
        out += '\n';
        out.append(static_cast<size_t>(depth) * 2, ' ');
    }
}

auto write(std::string& out, const Json& value, JsonStyle style, int depth) -> void {
    switch (value.type()) {
        case Json::Type::Null:
            out += "null";
            return;
        case Json::Type::Bool:
            out += value.asBool() ? "true" : "false";
            return;
        case Json::Type::Int:
            writeNumber(out, value.asInt());
            return;
        case Json::Type::UInt:
            writeNumber(out, value.asUInt());
            return;
        case Json::Type::Double:
            writeDouble(out, value.asDouble());
            return;
        case Json::Type::String:
            writeString(out, value.asString());
            return;
        case Json::Type::Array: {
            const auto& array = value.asArray();
            if (array.empty()) {
                out += "[]";
                return;
            }
            out += '[';
            bool first = true;
            for (const auto& item : array) {
                if (!first) {
                    out += ',';
                }
                first = false;
                newline(out, style, depth + 1);
                write(out, item, style, depth + 1);
            }
            newline(out, style, depth);
            out += ']';
            return;
        }
        case Json::Type::Object: {
            const auto& object = value.asObject();
            if (object.empty()) {
                out += "{}";
                return;
            }
            out += '{';
            bool first = true;
            for (const auto& [key, item] : object) {
                if (!first) {
                    out += ',';
                }
                first = false;
                newline(out, style, depth + 1);
                writeString(out, key);
                out += style == JsonStyle::Pretty ? ": " : ":";
                write(out, item, style, depth + 1);
            }
            newline(out, style, depth);
            out += '}';
            return;
        }
    }
}

}  // namespace

auto Json::object() -> Json {
    Json value;
    value.m_value = Object{};
    return value;
}

auto Json::array() -> Json {
    Json value;
    value.m_value = Array{};
    return value;
}

auto Json::type() const -> Type {
    return static_cast<Type>(m_value.index());
}

auto Json::isNumber() const -> bool {
    const auto t = type();
    return t == Type::Int || t == Type::UInt || t == Type::Double;
}

auto Json::asBool() const -> bool {
    if (!isBool()) {
        typeMismatch(Type::Bool, type());
    }
    return std::get<bool>(m_value);
}

auto Json::asInt() const -> int64_t {
    if (type() != Type::Int) {
        typeMismatch(Type::Int, type());
    }
    return std::get<int64_t>(m_value);
}

auto Json::asUInt() const -> uint64_t {
    if (type() != Type::UInt) {
        typeMismatch(Type::UInt, type());
    }
    return std::get<uint64_t>(m_value);
}

auto Json::asDouble() const -> double {
    switch (type()) {
        case Type::Int:
            return static_cast<double>(std::get<int64_t>(m_value));
        case Type::UInt:
            return static_cast<double>(std::get<uint64_t>(m_value));
        case Type::Double:
            return std::get<double>(m_value);
        default:
            typeMismatch(Type::Double, type());
    }
}

auto Json::asString() const -> const std::string& {
    if (!isString()) {
        typeMismatch(Type::String, type());
    }
    return std::get<std::string>(m_value);
}

auto Json::asArray() const -> const Array& {
    if (!isArray()) {
        typeMismatch(Type::Array, type());
    }
    return std::get<Array>(m_value);
}

auto Json::asObject() const -> const Object& {
    if (!isObject()) {
        typeMismatch(Type::Object, type());
    }
    return std::get<Object>(m_value);
}

auto Json::operator[](std::string_view key) -> Json& {
    if (isNull()) {
        m_value = Object{};
    }
    if (!isObject()) {
        typeMismatch(Type::Object, type());
    }
    auto& object = std::get<Object>(m_value);
    for (auto& [name, value] : object) {
        if (name == key) {
            return value;
        }
    }
    object.emplace_back(std::string(key), Json());
    return object.back().second;
}

auto Json::find(std::string_view key) const -> const Json* {
    if (!isObject()) {
        return nullptr;
    }
    for (const auto& [name, value] : std::get<Object>(m_value)) {
        if (name == key) {
            return &value;
        }
    }
    return nullptr;
}

auto Json::at(std::string_view key) const -> const Json& {
    const Json* value = find(key);
    if (value == nullptr) {
        throw std::out_of_range("JSON: no member '" + std::string(key) + "'");
    }
    return *value;
}

auto Json::at(size_t index) const -> const Json& {
    const auto& array = asArray();
    if (index >= array.size()) {
        throw std::out_of_range("JSON: index " + std::to_string(index) + " out of range");
    }
    return array[index];
}

auto Json::element(size_t index) -> Json& {
    if (!isArray()) {
        typeMismatch(Type::Array, type());
    }
    auto& array = std::get<Array>(m_value);
    if (index >= array.size()) {
        throw std::out_of_range("JSON: index " + std::to_string(index) + " out of range");
    }
    return array[index];
}

auto Json::pushBack(Json value) -> Json& {
    if (isNull()) {
        m_value = Array{};
    }
    if (!isArray()) {
        typeMismatch(Type::Array, type());
    }
    auto& array = std::get<Array>(m_value);
    array.push_back(std::move(value));
    return array.back();
}

auto Json::size() const -> size_t {
    if (isArray()) {
        return std::get<Array>(m_value).size();
    }
    if (isObject()) {
        return std::get<Object>(m_value).size();
    }
    return 0;
}

auto toString(const Json& value, JsonStyle style) -> std::string {
    std::string out;
    write(out, value, style, 0);
    return out;
}

auto floatToDouble(float value) -> double {
    if (!std::isfinite(value)) {
        return static_cast<double>(value);
    }
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer) - 1, value);
    *result.ptr = '\0';
    return std::strtod(buffer, nullptr);
}

}  // namespace rp::cli
