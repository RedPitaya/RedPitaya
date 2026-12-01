#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <random>
#include <stdexcept>
#include <type_traits>

#include "rp-cli/json.h"

using rp::cli::Json;
using rp::cli::JsonStyle;
using rp::cli::toString;

TEST(Json, Scalars) {
    EXPECT_EQ(toString(Json()), "null");
    EXPECT_EQ(toString(Json(nullptr)), "null");
    EXPECT_EQ(toString(Json(true)), "true");
    EXPECT_EQ(toString(Json(false)), "false");
    EXPECT_EQ(toString(Json(0)), "0");
    EXPECT_EQ(toString(Json(-42)), "-42");
    EXPECT_EQ(toString(Json(42u)), "42");
    EXPECT_EQ(toString(Json("text")), "\"text\"");
    EXPECT_EQ(toString(Json(std::string("s"))), "\"s\"");
    EXPECT_EQ(toString(Json(std::string_view("v"))), "\"v\"");
}

TEST(Json, IntegerTypesKeepTheirSign) {
    EXPECT_EQ(Json(int8_t{-1}).type(), Json::Type::Int);
    EXPECT_EQ(Json(uint8_t{255}).type(), Json::Type::UInt);
    EXPECT_EQ(Json(uint32_t{4000000000u}).type(), Json::Type::UInt);
    EXPECT_EQ(Json(true).type(), Json::Type::Bool);
    EXPECT_EQ(Json(int8_t{-1}).type(), Json::Type::Int);
    EXPECT_EQ(Json(static_cast<signed char>(-1)).type(), Json::Type::Int);
    EXPECT_EQ(Json(static_cast<unsigned char>(200)).type(), Json::Type::UInt);
    // plain char differs between x86 and ARM: not accepted
    static_assert(!std::is_constructible_v<Json, char>);
    static_assert(!std::is_constructible_v<Json, char8_t>);
    static_assert(!std::is_constructible_v<Json, wchar_t>);
    static_assert(std::is_constructible_v<Json, int8_t>);
}

TEST(Json, PointersAreNotBools) {
    // Json(&value) would otherwise become true through the pointer-to-bool conversion
    static_assert(!std::is_constructible_v<Json, int*>);
    static_assert(!std::is_constructible_v<Json, const double*>);
    static_assert(!std::is_constructible_v<Json, void*>);
    // C strings stay strings, also non-const ones (argv)
    char buffer[] = "argv";
    char* mutableString = buffer;
    EXPECT_EQ(toString(Json(mutableString)), "\"argv\"");
    const char* nullString = nullptr;
    EXPECT_EQ(toString(Json(nullString)), "\"\"");
}

TEST(Json, IntegerLimits) {
    EXPECT_EQ(toString(Json(std::numeric_limits<int64_t>::min())), "-9223372036854775808");
    EXPECT_EQ(toString(Json(std::numeric_limits<int64_t>::max())), "9223372036854775807");
    EXPECT_EQ(toString(Json(std::numeric_limits<uint64_t>::max())), "18446744073709551615");
}

TEST(Json, Doubles) {
    EXPECT_EQ(toString(Json(0.1)), "0.1");
    EXPECT_EQ(toString(Json(1.5f)), "1.5");
    EXPECT_EQ(toString(Json(-0.0)), "-0");
    EXPECT_EQ(toString(Json(1e300)), "1e+300");
    EXPECT_EQ(toString(Json(1e-300)), "1e-300");
    EXPECT_EQ(toString(Json(125000000.0)), "125000000");
    EXPECT_EQ(toString(Json(0.0)), "0");
    // positional notation for 1e-6 <= |v| < 1e21, scientific outside
    EXPECT_EQ(toString(Json(1e-6)), "0.000001");
    EXPECT_EQ(toString(Json(1e-7)), "1e-07");
    EXPECT_EQ(toString(Json(1e20)), "100000000000000000000");
    EXPECT_EQ(toString(Json(1e21)), "1e+21");
    EXPECT_EQ(toString(Json(-2.5e-9)), "-2.5e-09");
}

TEST(Json, DoublesRoundTrip) {
    std::mt19937_64 rng(12345);
    std::uniform_real_distribution<double> mantissa(-10.0, 10.0);
    std::uniform_int_distribution<int> exponent(-30, 30);
    for (int i = 0; i < 20000; ++i) {
        const double value = mantissa(rng) * std::pow(10.0, exponent(rng));
        const std::string text = toString(Json(value));
        EXPECT_EQ(std::strtod(text.c_str(), nullptr), value) << text;
    }
}

TEST(Json, NonFiniteDoublesBecomeNull) {
    EXPECT_EQ(toString(Json(std::nan(""))), "null");
    EXPECT_EQ(toString(Json(std::numeric_limits<double>::infinity())), "null");
    EXPECT_EQ(toString(Json(-std::numeric_limits<double>::infinity())), "null");
}

TEST(Json, StringEscaping) {
    EXPECT_EQ(toString(Json("a\"b\\c")), R"("a\"b\\c")");
    EXPECT_EQ(toString(Json("\b\f\n\r\t")), R"("\b\f\n\r\t")");
    EXPECT_EQ(toString(Json(std::string("\x01\x1f", 2))), R"("\u0001\u001f")");
    EXPECT_EQ(toString(Json(std::string("a\0b", 3))), R"("a\u0000b")");
    EXPECT_EQ(toString(Json("/")), "\"/\"");
}

TEST(Json, ValidUtf8IsKept) {
    EXPECT_EQ(toString(Json("\xC3\xA9")), "\"\xC3\xA9\"");                  // U+00E9
    EXPECT_EQ(toString(Json("\xE2\x82\xAC")), "\"\xE2\x82\xAC\"");          // U+20AC
    EXPECT_EQ(toString(Json("\xF0\x9F\x98\x80")), "\"\xF0\x9F\x98\x80\"");  // U+1F600
}

TEST(Json, InvalidUtf8BecomesReplacementChar) {
    const std::string fffd = "\xEF\xBF\xBD";
    EXPECT_EQ(toString(Json("\xFF")), "\"" + fffd + "\"");                                   // never valid
    EXPECT_EQ(toString(Json("\xC3")), "\"" + fffd + "\"");                                   // truncated
    EXPECT_EQ(toString(Json("\xC0\xAF")), "\"" + fffd + fffd + "\"");                        // overlong
    EXPECT_EQ(toString(Json("\xE0\x80\xAF")), "\"" + fffd + fffd + fffd + "\"");             // overlong
    EXPECT_EQ(toString(Json("\xED\xA0\x80")), "\"" + fffd + fffd + fffd + "\"");             // surrogate
    EXPECT_EQ(toString(Json("\xF4\x90\x80\x80")), "\"" + fffd + fffd + fffd + fffd + "\"");  // > U+10FFFF
    EXPECT_EQ(toString(Json("a\xFF"
                            "b")),
              "\"a" + fffd + "b\"");
}

TEST(Json, InvalidUtf8MaximalSubpartIsOneReplacement) {
    // Unicode: a truncated but otherwise valid prefix is one U+FFFD, not one per byte
    const std::string fffd = "\xEF\xBF\xBD";
    EXPECT_EQ(toString(Json("\xE2\x82z")), "\"" + fffd + "z\"");                    // 3-byte cut after 2
    EXPECT_EQ(toString(Json("\xF0\x9F\x98")), "\"" + fffd + "\"");                  // 4-byte cut at the end
    EXPECT_EQ(toString(Json("\xF0\x9F\x98\xC3\xA9")), "\"" + fffd + "\xC3\xA9\"");  // then a valid char
    EXPECT_EQ(toString(Json("\xE0\xA0")), "\"" + fffd + "\"");                      // valid 2nd byte of E0, cut
    EXPECT_EQ(toString(Json("\xF4\x8F\xBF\xBF")), "\"\xF4\x8F\xBF\xBF\"");          // U+10FFFF is valid
    EXPECT_EQ(toString(Json("\xED\x9F\xBF")), "\"\xED\x9F\xBF\"");                  // U+D7FF is valid
}

TEST(Json, ObjectKeepsInsertionOrder) {
    Json o = Json::object();
    o["zeta"] = 1;
    o["alpha"] = 2;
    o["mid"] = 3;
    EXPECT_EQ(toString(o), R"({"zeta":1,"alpha":2,"mid":3})");
}

TEST(Json, ReplacingKeyKeepsPosition) {
    Json o = Json::object();
    o["a"] = 1;
    o["b"] = 2;
    o["a"] = "x";
    EXPECT_EQ(toString(o), R"({"a":"x","b":2})");
    EXPECT_EQ(o.size(), 2u);
}

TEST(Json, NullBecomesObjectOrArray) {
    Json o;
    o["k"] = true;
    EXPECT_TRUE(o.isObject());
    Json a;
    a.pushBack(1);
    a.pushBack("two");
    EXPECT_TRUE(a.isArray());
    EXPECT_EQ(toString(a), R"([1,"two"])");
}

TEST(Json, Nesting) {
    Json root = Json::object();
    root["fast_adc"]["channels"] = 2;
    root["fast_adc"]["gain"].pushBack(Json::object())["lv"] = 1.0;
    root["empty_obj"] = Json::object();
    root["empty_arr"] = Json::array();
    EXPECT_EQ(toString(root), R"({"fast_adc":{"channels":2,"gain":[{"lv":1}]},"empty_obj":{},"empty_arr":[]})");
}

TEST(Json, Pretty) {
    Json root = Json::object();
    root["a"] = 1;
    root["b"].pushBack(true);
    root["b"].pushBack(Json::object());
    EXPECT_EQ(toString(root, JsonStyle::Pretty), "{\n  \"a\": 1,\n  \"b\": [\n    true,\n    {}\n  ]\n}");
}

TEST(Json, Access) {
    Json o = Json::object();
    o["n"] = 5;
    o["s"] = "x";
    EXPECT_EQ(o.at("n").asInt(), 5);
    EXPECT_DOUBLE_EQ(o.at("n").asDouble(), 5.0);
    EXPECT_EQ(o.at("s").asString(), "x");
    EXPECT_EQ(o.find("missing"), nullptr);
    EXPECT_THROW(static_cast<void>(o.at("missing")), std::out_of_range);
    EXPECT_THROW(static_cast<void>(o.at("s").asInt()), std::logic_error);
}

TEST(Json, TypeMismatchOnMutation) {
    Json s = "text";
    EXPECT_THROW(s["k"], std::logic_error);
    EXPECT_THROW(s.pushBack(1), std::logic_error);
    Json a = Json::array();
    EXPECT_THROW(a["k"], std::logic_error);
}

TEST(Json, ArrayIndex) {
    Json a = Json::array();
    a.pushBack(10);
    EXPECT_EQ(a.at(size_t{0}).asInt(), 10);
    EXPECT_THROW(static_cast<void>(a.at(size_t{1})), std::out_of_range);
}

TEST(Json, FloatToDouble) {
    EXPECT_EQ(rp::cli::floatToDouble(1.8f), 1.8);
    EXPECT_EQ(rp::cli::floatToDouble(1.1f), 1.1);
    EXPECT_EQ(rp::cli::floatToDouble(0.25f), 0.25);
    EXPECT_EQ(rp::cli::floatToDouble(-3.5f), -3.5);
    EXPECT_EQ(rp::cli::toString(rp::cli::Json(rp::cli::floatToDouble(1.8f))), "1.8");
    EXPECT_TRUE(std::isnan(rp::cli::floatToDouble(std::numeric_limits<float>::quiet_NaN())));
    EXPECT_TRUE(std::isinf(rp::cli::floatToDouble(std::numeric_limits<float>::infinity())));
}
