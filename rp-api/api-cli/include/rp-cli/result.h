/**
 * @brief The fields of the JSON result: declared once in the option table, written through
 *        their handles, described by --describe from the same declaration.
 *
 *   const FieldRef rate = spec.field("fast_adc.rate_hz", FieldType::UInt, "ADC sample rate").unit("Hz").action("print");
 *   const FieldRef maxV = spec.field("channels[].max_v", FieldType::Float, "Maximum per channel").unit("V");
 *   out.set(rate, 125000000u);
 *   out.set(maxV, {channel}, 0.98);   // one index per "[]" of the path
 *
 * Before the envelope is printed the result is checked against the declarations of the action:
 * no field that is not declared, every declared field present, null only where it is allowed.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_RESULT_H
#define RP_CLI_RESULT_H

#include <cstddef>
#include <initializer_list>
#include <string>
#include <vector>

#include "rp-cli/json.h"

namespace rp::cli {

enum class FieldType { Bool, Int, UInt, Float, String, Any };

auto fieldTypeName(FieldType type) -> const char*;  // "bool", "int", ...

// A field of the JSON result. path: names of lowercase letters, digits and '_' separated by '.',
// a name ending in "[]" is an array ("slow_adc[].bits"; "fast_dac.out_full_scale_v[]" is an array
// of values).
struct ResultField {
    std::string path;
    FieldType type = FieldType::Any;
    std::string unit;  // "Hz", "V"; "" if none
    std::string help;
    std::string action;     // the action that returns it; "" for every action
    bool nullable = false;  // may be null (a value that could not be read)
};

// The handle of a declared field, returned by ToolSpec::field().
class FieldRef {
   public:
    FieldRef() = default;  // no field: fieldAt() throws for it
    explicit FieldRef(size_t index) : m_index(index) {}
    auto index() const -> size_t { return m_index; }

   private:
    size_t m_index = static_cast<size_t>(-1);
};

// Is the path of the form above?
auto validFieldPath(const std::string& path) -> bool;

// Does the value fit the type (and null the nullable flag)? UInt takes non-negative integers,
// Float any number, Any everything.
auto fieldValueFits(const ResultField& field, const Json& value) -> bool;

// Puts value at the path of field into root, one index per "[]"; objects and arrays are created,
// an array grows with nulls up to the index. std::logic_error if the number of indices does not
// match the path, or a part of the path is already something else.
auto setAtPath(Json& root, const ResultField& field, std::initializer_list<size_t> indices, Json value) -> void;
auto setAtPath(Json& root, const ResultField& field, const std::vector<size_t>& indices, Json value) -> void;

// setAtPath with the type check: a value that does not fit the field is E_INTERNAL in strict mode;
// otherwise it is written and the check before the envelope reports it as a warning.
auto setField(Json& root, const ResultField& field, std::initializer_list<size_t> indices, Json value) -> void;
auto setField(Json& root, const ResultField& field, const std::vector<size_t>& indices, Json value) -> void;

// The result against the declared fields of the action (fields with action == "" or == action):
// returns one line per problem: a value at a path that is not declared, a declared path that is
// missing (in every element of its arrays), null where it is not allowed, a value of the wrong type.
auto checkResult(const std::vector<ResultField>& fields, const std::string& action, const Json& result) -> std::vector<std::string>;

// Strict mode: a problem of the result is an E_INTERNAL error instead of a warning. On with the
// environment variable RP_CLI_STRICT=1; testing::runInProcess turns it on for the unit tests of the
// tools, the board tests set it for the tools they run. Off in normal use: a mismatch is a warning.
auto strictResults() -> bool;

}  // namespace rp::cli

#endif  // RP_CLI_RESULT_H
