/**
 * @brief Minimal JSON value and serializer for the console tools.
 *
 * The tools only write JSON (the result envelope, --describe); parsing is done by the consumers
 * (the MCP server, tests). No external dependencies, so the core library also builds where
 * RapidJSON or jsoncpp are not available.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_JSON_H
#define RP_CLI_JSON_H

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace rp::cli {

class Json {
   public:
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>;  // insertion order is kept

    enum class Type { Null, Bool, Int, UInt, Double, String, Array, Object };

    Json() = default;  // null
    Json(std::nullptr_t) {}
    Json(bool value) : m_value(value) {}

    // Character types are rejected: plain char is signed on x86 and unsigned on ARM, so Json('a')
    // would be an int on one and a uint on the other. int8_t/uint8_t (signed/unsigned char) are numbers.
    template <typename T>
    static constexpr bool kIsCharType = std::same_as<T, char> || std::same_as<T, wchar_t> || std::same_as<T, char8_t> || std::same_as<T, char16_t> || std::same_as<T, char32_t>;

    template <std::signed_integral T>
    requires(!std::same_as<T, bool> && !kIsCharType<T>) Json(T value) : m_value(static_cast<int64_t>(value)) {}

    template <std::unsigned_integral T>
    requires(!std::same_as<T, bool> && !kIsCharType<T>) Json(T value) : m_value(static_cast<uint64_t>(value)) {}

    template <typename T>
    requires kIsCharType<T> Json(T) = delete;

    // A pointer would silently convert to bool (Json(&value) == true). Only C strings are accepted.
    template <typename T>
    requires(!kIsCharType<std::remove_cv_t<T>>) Json(T*) = delete;

    template <std::floating_point T>
    Json(T value) : m_value(static_cast<double>(value)) {}

    Json(const char* value) : m_value(std::string(value ? value : "")) {}
    Json(std::string value) : m_value(std::move(value)) {}
    Json(std::string_view value) : m_value(std::string(value)) {}

    static auto object() -> Json;
    static auto array() -> Json;

    auto type() const -> Type;
    auto isNull() const -> bool { return type() == Type::Null; }
    auto isBool() const -> bool { return type() == Type::Bool; }
    auto isNumber() const -> bool;
    auto isString() const -> bool { return type() == Type::String; }
    auto isArray() const -> bool { return type() == Type::Array; }
    auto isObject() const -> bool { return type() == Type::Object; }

    // Typed access; std::logic_error on a type mismatch. asDouble() also accepts integers.
    auto asBool() const -> bool;
    auto asInt() const -> int64_t;
    auto asUInt() const -> uint64_t;
    auto asDouble() const -> double;
    auto asString() const -> const std::string&;
    auto asArray() const -> const Array&;
    auto asObject() const -> const Object&;

    // Object member; a null value becomes an empty object first. std::logic_error for other types.
    // A missing key is appended; an existing key keeps its position.
    auto operator[](std::string_view key) -> Json&;
    // Existing object member or nullptr.
    auto find(std::string_view key) const -> const Json*;
    // Existing object member; std::out_of_range if missing.
    auto at(std::string_view key) const -> const Json&;
    // Array element by index; std::out_of_range if missing.
    auto at(size_t index) const -> const Json&;
    // Mutable array element; std::logic_error if not an array, std::out_of_range if missing.
    auto element(size_t index) -> Json&;

    // Appends to an array; a null value becomes an empty array first. Returns the new element.
    auto pushBack(Json value) -> Json&;

    // Number of elements of an array or members of an object, 0 for other types.
    auto size() const -> size_t;

   private:
    std::variant<std::nullptr_t, bool, int64_t, uint64_t, double, std::string, Array, Object> m_value;
};

enum class JsonStyle { Compact, Pretty };

// Serializes to UTF-8 JSON text. Rules:
//  - strings: '"', '\\' and control characters are escaped; invalid UTF-8 becomes U+FFFD;
//  - doubles: shortest round-trip form; NaN and infinities become null;
//  - integers: exact (int64/uint64);
//  - Pretty: two-space indent, no trailing newline.
auto toString(const Json& value, JsonStyle style = JsonStyle::Compact) -> std::string;

// A float (hardware profiles, librp) as the double of its shortest decimal form: 1.8f -> 1.8, not
// 1.7999999523162842. Non-finite values stay as they are.
auto floatToDouble(float value) -> double;

}  // namespace rp::cli

#endif  // RP_CLI_JSON_H
