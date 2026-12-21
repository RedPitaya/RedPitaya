/**
 * @brief Parsing the command line by the option table.
 *
 * Forms, checked in this order for every argument:
 *   1. "--": everything after it is positional;
 *   2. an exact form of an action or an option alias ("-pa", "-sdac", "-calib"): before the short
 *      options, so the old single-dash long names keep working; no prefix matching;
 *   3. "--name=value", "--name value", "--flag", "--no-name" (Bool);
 *   4. "-x value", "-x=value", "-xvalue" (only attachedValue options), "-x"; no clusters ("-abc");
 *   5. anything else is positional: the arguments of the action first, then the positional options.
 * A value may start with '-' ("-l -0.5"); a negative number is positional, not an option.
 * Every error is a CliError: E_PARAM, or E_RANGE for a number out of range, with details.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_PARSE_H
#define RP_CLI_PARSE_H

#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "rp-cli/error.h"
#include "rp-cli/spec.h"
#include "rp-cli/units.h"

namespace rp::cli {

// A deprecated option or action that was used; run() turns it into a warning.
struct DeprecatedUse {
    std::string form;  // as given: "-sdac", "--old"
    Deprecation info;
};

class Values {
   public:
    // The chosen action ("" if the tool has actions but none was given and none is the default).
    auto action() const -> const std::string& { return m_action; }
    // The form the action was given with ("-v"), empty for the default action.
    auto actionForm() const -> const std::string& { return m_actionForm; }

    // Given on the command line, or has a default.
    auto has(std::string_view name) const -> bool;
    // Given on the command line (an option or an argument of the action).
    auto isExplicit(std::string_view name) const -> bool;
    // The first value (given or default); nullptr if none.
    auto raw(std::string_view name) const -> const Value*;
    // Every value of a repeatable option or a variadic argument.
    auto all(std::string_view name) const -> std::vector<Value>;

    // Typed access. Throws CliError(E_INTERNAL) if there is no value or it does not fit T: that is
    // a mistake of the tool, not of the user.
    template <typename T>
    auto get(std::string_view name) const -> T;
    template <typename T>
    auto getOr(std::string_view name, T fallback) const -> T {
        return has(name) ? get<T>(name) : fallback;
    }
    // Every value of a repeatable option, typed: getAll<KeyValue>("set").
    template <typename T>
    auto getAll(std::string_view name) const -> std::vector<T>;

    auto deprecatedUses() const -> const std::vector<DeprecatedUse>& { return m_deprecated; }

    // Used by parse().
    auto addDeprecatedUse(DeprecatedUse use) -> void { m_deprecated.push_back(std::move(use)); }
    auto setAction(std::string name, std::string form) -> void;
    auto add(const std::string& name, Value value) -> void;
    auto setDefault(const std::string& name, Value value) -> void;

   private:
    std::string m_action;
    std::string m_actionForm;
    std::map<std::string, std::vector<Value>, std::less<>> m_values;
    std::map<std::string, Value, std::less<>> m_defaults;
    std::vector<DeprecatedUse> m_deprecated;
};

// argv[0] is the program name and is skipped.
auto parse(const ToolSpec& spec, int argc, char** argv) -> Values;

// The default of an option in the form the parser gives values: "5s" of a Duration -> 5.0.
auto normalizedDefault(const OptionSpec& option) -> Value;

// The E_RANGE error of the parser for a value the body checks itself, because the range depends on
// other options (the amplitude on --load) or on the board state. `option`: the option name, `why`:
// what the range depends on ("with --load 50ohm"). Returns if the value is in the range.
auto requireInRange(std::string_view option, double value, const Range& range, std::string_view why = {}) -> void;

namespace detail {
[[noreturn]] auto badValueType(std::string_view name, const char* wanted) -> void;
}

namespace detail {
// One value as T; `name` for the message of a mismatch (a mistake of the tool).
template <typename T>
auto valueAs(const Value* v, std::string_view name) -> T;
}  // namespace detail

template <typename T>
auto Values::get(std::string_view name) const -> T {
    const Value* v = raw(name);
    if (v == nullptr) {
        fail(Exit::Internal, "No value for '" + std::string(name) + "'");
    }
    return detail::valueAs<T>(v, name);
}

template <typename T>
auto Values::getAll(std::string_view name) const -> std::vector<T> {
    std::vector<T> out;
    for (const Value& v : all(name)) {
        out.push_back(detail::valueAs<T>(&v, name));
    }
    return out;
}

template <typename T>
auto detail::valueAs(const Value* v, std::string_view name) -> T {
    if constexpr (std::is_same_v<T, bool>) {
        if (const auto* b = std::get_if<bool>(v)) {
            return *b;
        }
        detail::badValueType(name, "bool");
    } else if constexpr (std::is_same_v<T, Duration>) {
        if (const auto* d = std::get_if<double>(v)) {
            Duration out;
            out.infinite = std::isinf(*d);
            if (!out.infinite) {
                // rounded: "100us" is 9.99999...e-5 s as a double, cut down it would be 99999 ns
                out.value = std::chrono::round<std::chrono::nanoseconds>(std::chrono::duration<double>(*d));
            }
            return out;
        }
        detail::badValueType(name, "duration");
    } else if constexpr (std::is_same_v<T, KeyValue>) {
        if (const auto* s = std::get_if<std::string>(v)) {
            const auto eq = s->find('=');
            return KeyValue{s->substr(0, eq), eq == std::string::npos ? std::string() : s->substr(eq + 1)};
        }
        detail::badValueType(name, "KEY=VALUE");
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (const auto* s = std::get_if<std::string>(v)) {
            return *s;
        }
        return valueToString(*v);
    } else if constexpr (std::is_floating_point_v<T>) {
        if (const auto* d = std::get_if<double>(v)) {
            return static_cast<T>(*d);
        }
        if (const auto* i = std::get_if<int64_t>(v)) {
            return static_cast<T>(*i);
        }
        if (const auto* u = std::get_if<uint64_t>(v)) {
            return static_cast<T>(*u);
        }
        detail::badValueType(name, "number");
    } else if constexpr (std::is_integral_v<T>) {
        // the value was range-checked by its type when parsed; a narrower T is checked here
        if (const auto* i = std::get_if<int64_t>(v)) {
            if (std::in_range<T>(*i)) {
                return static_cast<T>(*i);
            }
        } else if (const auto* u = std::get_if<uint64_t>(v)) {
            if (std::in_range<T>(*u)) {
                return static_cast<T>(*u);
            }
        }
        detail::badValueType(name, "integer that fits the requested type");
    } else {
        static_assert(sizeof(T) == 0, "Values::get: unsupported type");
    }
}

}  // namespace rp::cli

#endif  // RP_CLI_PARSE_H
