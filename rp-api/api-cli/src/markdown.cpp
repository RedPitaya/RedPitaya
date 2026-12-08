/**
 * @brief The reference part of a README made from a --describe document.
 *
 * Only the C++ standard library and json.h: the description of a tool that is not built on rp-cli
 * (rpsa_client) is rendered the same way.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "rp-cli/help.h"

namespace rp::cli {

namespace {

auto member(const Json& object, const char* key) -> const Json& {
    static const Json null;
    const Json* j = object.isObject() ? object.find(key) : nullptr;
    return j != nullptr ? *j : null;
}

auto str(const Json& object, const char* key) -> std::string {
    const Json& j = member(object, key);
    return j.isString() ? j.asString() : std::string();
}

auto items(const Json& object, const char* key) -> const Json::Array& {
    static const Json::Array none;
    const Json& j = member(object, key);
    return j.isArray() ? j.asArray() : none;
}

// A table cell: one line, "|" escaped.
auto cell(const std::string& text) -> std::string {
    std::string out;
    for (const char c : text) {
        if (c == '|') {
            out += "\\|";
        } else if (c == '\n' || c == '\r') {
            out += ' ';
        } else {
            out += c;
        }
    }
    return out;
}

auto join(const Json::Array& list, const std::string& separator) -> std::string {
    std::string out;
    for (const auto& item : list) {
        if (!out.empty()) {
            out += separator;
        }
        out += item.isString() ? item.asString() : toString(item);
    }
    return out;
}

// A double as Python prints it (repr): the shortest round-trip digits, positional for exponents
// -4..15 with at least one digit after the point, otherwise "1e-06" (two exponent digits at least).
auto reprDouble(double value) -> std::string {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::scientific);
    std::string s(buffer, result.ptr);
    std::string sign;
    if (!s.empty() && s[0] == '-') {
        sign = "-";
        s.erase(0, 1);
    }
    const size_t e = s.find('e');
    std::string digits = s.substr(0, e);
    const int exponent = std::atoi(s.c_str() + e + 1);
    if (digits.size() > 1) {
        digits.erase(1, 1);  // the point
    }
    if (exponent >= -4 && exponent < 16) {
        std::string out;
        if (exponent < 0) {
            out = "0." + std::string(static_cast<size_t>(-exponent - 1), '0') + digits;
        } else if (digits.size() <= static_cast<size_t>(exponent) + 1) {
            out = digits + std::string(static_cast<size_t>(exponent) + 1 - digits.size(), '0') + ".0";
        } else {
            out = digits.substr(0, static_cast<size_t>(exponent) + 1) + "." + digits.substr(static_cast<size_t>(exponent) + 1);
        }
        return sign + out;
    }
    std::string mantissa = digits.substr(0, 1);
    if (digits.size() > 1) {
        mantissa += "." + digits.substr(1);
    }
    const int magnitude = std::abs(exponent);
    return sign + mantissa + "e" + (exponent < 0 ? "-" : "+") + (magnitude < 10 ? "0" : "") + std::to_string(magnitude);
}

// A value as the README shows it: a number as it reads in the JSON text (a whole number without a
// point, otherwise as Python prints a float), true/false as True/False, a string as it is.
auto valueText(const Json& value) -> std::string {
    switch (value.type()) {
        case Json::Type::Null:
            return "None";
        case Json::Type::Bool:
            return value.asBool() ? "True" : "False";
        case Json::Type::String:
            return value.asString();
        case Json::Type::Double: {
            const std::string text = toString(value);
            if (text.find_first_of(".eE") == std::string::npos) {
                return text == "-0" ? "0" : text;
            }
            return reprDouble(value.asDouble());
        }
        default:
            return toString(value);
    }
}

auto deprecationNote(const Json& item) -> std::string {
    const Json& d = member(item, "deprecated");
    if (!d.isObject()) {
        return "";
    }
    std::string note = " (deprecated";
    if (!str(d, "since").empty()) {
        note += " since " + str(d, "since");
    }
    if (!str(d, "replacement").empty()) {
        note += "; use " + str(d, "replacement");
    }
    if (!str(d, "note").empty()) {
        note += "; " + str(d, "note");
    }
    return note + ")";
}

auto optionValue(const Json& o) -> std::string {
    const std::string type = str(o, "type");
    if (type == "flag") {
        return "flag";
    }
    std::string value = type;
    const auto& choices = items(o, "enum");
    if (!choices.empty()) {
        value = join(choices, "|");
    }
    if (!str(o, "unit").empty()) {
        value += " (" + str(o, "unit") + ")";
    }
    const Json& minimum = member(o, "minimum");
    const Json& maximum = member(o, "maximum");
    if (!minimum.isNull() && !maximum.isNull()) {
        value += " " + valueText(minimum) + ".." + valueText(maximum);
    } else if (!minimum.isNull()) {
        value += " >= " + valueText(minimum);
    } else if (!maximum.isNull()) {
        value += " <= " + valueText(maximum);
    }
    if (!member(o, "default").isNull()) {
        value += ", default " + valueText(member(o, "default"));
    }
    return value;
}

// The long forms of the standard options, the usual ones first.
auto standardLine(const Json::Array& options) -> std::string {
    static const std::vector<std::string> usual = {"json", "quiet", "verbose", "help", "describe", "version"};
    std::vector<std::pair<size_t, std::string>> found;
    for (const auto& o : options) {
        if (!member(o, "standard").isBool() || !member(o, "standard").asBool()) {
            continue;
        }
        std::string form = "--" + str(o, "name");
        for (const auto& f : items(o, "forms")) {
            if (f.isString() && f.asString().rfind("--", 0) == 0) {
                form = f.asString();
                break;
            }
        }
        size_t rank = usual.size();
        for (size_t i = 0; i < usual.size(); ++i) {
            rank = usual[i] == str(o, "name") ? i : rank;
        }
        found.emplace_back(rank, form);
    }
    if (found.empty()) {
        return "";
    }
    std::vector<std::pair<size_t, std::string>> sorted;
    for (size_t rank = 0; rank <= usual.size(); ++rank) {
        for (const auto& f : found) {
            if (f.first == rank) {
                sorted.push_back(f);
            }
        }
    }
    const bool all = sorted.size() == usual.size() && sorted.back().first < usual.size();
    std::string line = all ? "Standard options of every rp-cli tool: " : "Standard options: ";
    for (size_t i = 0; i < sorted.size(); ++i) {
        line += (i == 0 ? "`" : ", `") + sorted[i].second + "`";
    }
    return line + ".";
}

}  // namespace

auto renderMarkdown(const Json& describe, const std::string& intro) -> std::string {
    std::vector<std::string> lines;
    std::string head = intro;
    while (!head.empty() && std::isspace(static_cast<unsigned char>(head.back())) != 0) {
        head.pop_back();
    }
    if (head.empty()) {
        head = "# " + str(describe, "tool") + "\n\n" + str(describe, "summary");
    }
    lines.push_back(head);
    lines.emplace_back();

    const auto& actions = items(describe, "actions");
    if (!actions.empty()) {
        lines.insert(lines.end(), {"## Actions", "", "| Action | What |", "|---|---|"});
        for (const auto& a : actions) {
            std::string forms = join(items(a, "forms"), " ");
            if (forms.empty()) {
                forms = str(a, "name");
            }
            const bool isDefault = member(a, "default").isBool() && member(a, "default").asBool();
            lines.push_back("| `" + forms + "`" + (isDefault ? " (default)" : "") + " | " + cell(str(a, "help") + deprecationNote(a)) + " |");
        }
    }

    lines.insert(lines.end(), {"", "## Options", ""});
    const Json& model = member(describe, "model");
    if (model.isObject()) {
        lines.push_back("For a " + str(model, "name") + "; `--help` and `--describe` on a board give the ranges and choices of its model.");
        lines.emplace_back();
    }
    // groups in the order of their first option; an option without a group goes under "Other"
    std::vector<std::pair<std::string, std::vector<const Json*>>> groups;
    const auto& options = items(describe, "options");
    for (const auto& o : options) {
        if ((member(o, "standard").isBool() && member(o, "standard").asBool()) || !member(o, "help").isString()) {
            continue;
        }
        const std::string group = str(o, "group").empty() ? "Other" : str(o, "group");
        auto it = groups.begin();
        while (it != groups.end() && it->first != group) {
            ++it;
        }
        if (it == groups.end()) {
            groups.emplace_back(group, std::vector<const Json*>{});
            it = groups.end() - 1;
        }
        it->second.push_back(&o);
    }
    for (const auto& [group, list] : groups) {
        lines.insert(lines.end(), {"", "**" + group + "**", "", "| Option | Value | What |", "|---|---|---|"});
        for (const Json* o : list) {
            lines.push_back("| `" + join(items(*o, "forms"), ", ") + "` | " + cell(optionValue(*o)) + " | " + cell(str(*o, "help") + deprecationNote(*o)) + " |");
        }
    }
    const std::string standard = standardLine(options);
    if (!standard.empty()) {
        lines.insert(lines.end(), {"", standard});
    }
    lines.emplace_back();

    const auto& examples = items(describe, "examples");
    if (!examples.empty()) {
        lines.insert(lines.end(), {"## Examples", ""});
        for (const auto& e : examples) {
            lines.insert(lines.end(), {"```", str(describe, "tool") + " " + str(e, "args"), "```", str(e, "help"), ""});
        }
    }

    lines.insert(lines.end(), {"## Exit codes", "", "| Code | Name | What to do |", "|---|---|---|"});
    for (const auto& c : items(describe, "exit_codes")) {
        lines.push_back("| " + valueText(member(c, "code")) + " | " + cell(str(c, "name")) + " | " + cell(str(c, "remedy")) + " |");
    }

    const auto& fields = items(describe, "result_fields");
    if (!fields.empty()) {
        lines.insert(lines.end(), {"", "With `--json` the result is one JSON envelope (`schema` `rp-cli/1`); its fields are listed by `--describe` (`result_fields`).", ""});
        lines.insert(lines.end(), {"## Result", "", "| Field | Type | Unit | Action | What |", "|---|---|---|---|---|"});
        for (const auto& f : fields) {
            const bool nullable = member(f, "nullable").isBool() && member(f, "nullable").asBool();
            lines.push_back("| `" + str(f, "path") + "` | " + cell(str(f, "type")) + (nullable ? " or null" : "") + " | " + cell(str(f, "unit")) + " | " +
                            cell(str(f, "action")) + " | " + cell(str(f, "help")) + " |");
        }
    }
    lines.emplace_back();

    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        out += lines[i];
        if (i + 1 < lines.size()) {
            out += '\n';
        }
    }
    return out;
}

}  // namespace rp::cli
