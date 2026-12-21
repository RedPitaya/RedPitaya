/**
 * @brief Parsing the command line by the option table.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/parse.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <optional>

#include "rp-cli/json.h"
#include "rp-cli/units.h"

namespace rp::cli {

namespace detail {
auto badValueType(std::string_view name, const char* wanted) -> void {
    fail(Exit::Internal, "The value of '" + std::string(name) + "' is not a " + wanted);
}
}  // namespace detail

// Values

auto Values::has(std::string_view name) const -> bool {
    return isExplicit(name) || m_defaults.find(name) != m_defaults.end();
}

auto Values::isExplicit(std::string_view name) const -> bool {
    const auto it = m_values.find(name);
    return it != m_values.end() && !it->second.empty();
}

auto Values::raw(std::string_view name) const -> const Value* {
    if (const auto it = m_values.find(name); it != m_values.end() && !it->second.empty()) {
        return &it->second.front();
    }
    if (const auto it = m_defaults.find(name); it != m_defaults.end()) {
        return &it->second;
    }
    return nullptr;
}

auto Values::all(std::string_view name) const -> std::vector<Value> {
    if (const auto it = m_values.find(name); it != m_values.end() && !it->second.empty()) {
        return it->second;
    }
    if (const auto it = m_defaults.find(name); it != m_defaults.end()) {
        return {it->second};
    }
    return {};
}

auto Values::setAction(std::string name, std::string form) -> void {
    m_action = std::move(name);
    m_actionForm = std::move(form);
}

auto Values::add(const std::string& name, Value value) -> void {
    m_values[name].push_back(std::move(value));
}

auto Values::setDefault(const std::string& name, Value value) -> void {
    m_defaults[name] = std::move(value);
}

namespace {

auto lower(std::string s) -> std::string {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

auto editDistance(const std::string& a, const std::string& b) -> size_t {
    std::vector<size_t> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) {
        row[j] = j;
    }
    for (size_t i = 1; i <= a.size(); ++i) {
        size_t diagonal = row[0];
        row[0] = i;
        for (size_t j = 1; j <= b.size(); ++j) {
            const size_t up = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = up;
        }
    }
    return row[b.size()];
}

// The closest candidate within 2 edits, or "".
auto suggest(const std::string& text, const std::vector<std::string>& candidates) -> std::string {
    std::string best;
    size_t bestDistance = 3;
    for (const auto& c : candidates) {
        const size_t d = editDistance(lower(text), lower(c));
        if (d < bestDistance) {
            bestDistance = d;
            best = c;
        }
    }
    return best;
}

auto isNumberLike(const std::string& t) -> bool {
    if (t.size() < 2 || t[0] != '-') {
        return false;
    }
    const char c = t[1];
    return std::isdigit(static_cast<unsigned char>(c)) || (c == '.' && t.size() > 2 && std::isdigit(static_cast<unsigned char>(t[2])));
}

auto toJsonList(const std::vector<std::string>& list) -> Json {
    Json a = Json::array();
    for (const auto& s : list) {
        a.pushBack(s);
    }
    return a;
}

// What a value is for, in messages and details: an option or an argument of an action.
struct Target {
    std::string label;  // "--size", "argument KEY of -v"
    std::string key;    // details key: "option" or "argument"
    std::string name;   // option or argument name
    Type type;
    const std::vector<std::string>* choices;
    const std::optional<Range>* range;
    std::string unit;       // may follow the number: "1MHz"
    bool infinite = false;  // Duration: "inf"
};

[[noreturn]] auto badValue(const Target& t, const std::string& text, const std::string& why, Json extra = Json::object(), std::string remedy = {}) -> void {
    Json d = Json::object();
    d[t.key] = t.name;
    d["value"] = text;
    d["expected"] = typeName(t.type);
    for (const auto& [k, v] : extra.asObject()) {
        d[k] = v;
    }
    fail(Exit::Param, "Invalid value '" + text + "' for " + t.label + ": " + why, d, std::move(remedy));
}

// At most one sign: "+5", "-5"; not "+-5" or "--5".
auto hasDoubleSign(std::string_view s) -> bool {
    return s.size() >= 2 && (s[0] == '+' || s[0] == '-') && (s[1] == '+' || s[1] == '-');
}

template <typename N>
auto parseInteger(const std::string& text, N& out) -> bool {
    std::string_view s = text;
    if (hasDoubleSign(s)) {
        return false;
    }
    bool negative = false;
    if (!s.empty() && (s.front() == '+' || s.front() == '-')) {
        negative = s.front() == '-';
        s.remove_prefix(1);
    }
    int base = 10;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s.remove_prefix(2);
    }
    if (s.empty() || s.front() == '-' || s.front() == '+') {
        return false;
    }
    uint64_t magnitude = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), magnitude, base);
    if (r.ec != std::errc() || r.ptr != s.data() + s.size()) {
        return false;
    }
    if constexpr (std::is_signed_v<N>) {
        if (negative) {
            if (magnitude > static_cast<uint64_t>(INT64_MAX) + 1) {
                return false;
            }
            out = magnitude == static_cast<uint64_t>(INT64_MAX) + 1 ? INT64_MIN : -static_cast<int64_t>(magnitude);
        } else {
            if (magnitude > static_cast<uint64_t>(INT64_MAX)) {
                return false;
            }
            out = static_cast<int64_t>(magnitude);
        }
    } else {
        if (negative && magnitude != 0) {
            return false;
        }
        out = magnitude;
    }
    return true;
}

auto checkRange(const Target& t, const std::string& text, double number) -> void {
    if (t.range != nullptr && t.range->has_value()) {
        const Range& r = **t.range;
        if (number < r.min || number > r.max) {
            Json d = Json::object();
            d[t.key] = t.name;
            d["value"] = text;
            d["parsed"] = number;
            d["range"]["min"] = r.min;
            d["range"]["max"] = r.max;
            const auto show = [&](double v) { return t.type == Type::Duration ? formatDuration(v) : valueToString(v); };
            fail(Exit::Range, "Value " + text + " of " + t.label + " is out of range [" + show(r.min) + ".." + show(r.max) + "]", d);
        }
    }
}

auto convert(const Target& t, const std::string& text) -> Value {
    switch (t.type) {
        case Type::Flag:
            return true;
        case Type::Bool: {
            const std::string v = lower(text);
            if (v == "1" || v == "true" || v == "on" || v == "yes") {
                return true;
            }
            if (v == "0" || v == "false" || v == "off" || v == "no") {
                return false;
            }
            badValue(t, text, "expected 1/0, true/false, on/off or yes/no");
        }
        case Type::Int: {
            int64_t v = 0;
            if (!parseInteger(text, v)) {
                // "2k", "1M": whole after the prefix
                const auto si = hasDoubleSign(text) ? std::nullopt : parseSi(text, t.unit);
                if (!si || *si != std::floor(*si) || *si < -9.2e18 || *si > 9.2e18) {
                    badValue(t, text, "expected an integer (SI prefixes allowed: 2k, 1M)");
                }
                v = static_cast<int64_t>(*si);
            }
            checkRange(t, text, static_cast<double>(v));
            return v;
        }
        case Type::UInt: {
            uint64_t v = 0;
            if (!parseInteger(text, v)) {
                const auto si = hasDoubleSign(text) ? std::nullopt : parseSi(text, t.unit);
                if (!si || *si != std::floor(*si) || *si < 0 || *si > 1.8e19) {
                    badValue(t, text, "expected a non-negative integer (SI prefixes allowed: 2k, 1M)");
                }
                v = static_cast<uint64_t>(*si);
            }
            checkRange(t, text, static_cast<double>(v));
            return v;
        }
        case Type::Float: {
            std::string_view s = text;
            if (hasDoubleSign(s)) {
                badValue(t, text, "expected a number");
            }
            if (!s.empty() && s.front() == '+') {
                s.remove_prefix(1);
            }
            double v = 0;
            const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
            if (s.empty() || r.ec != std::errc() || r.ptr != s.data() + s.size() || !std::isfinite(v)) {
                const auto si = parseSi(text, t.unit);  // "1M", "500m", "1MHz"
                if (!si) {
                    badValue(t, text, "expected a number (SI prefixes allowed: 1M, 2.5k, 500m" + (t.unit.empty() ? std::string(")") : ", 1M" + t.unit + ")"));
                }
                v = *si;
            }
            checkRange(t, text, v);
            return v;
        }
        case Type::Duration: {
            const auto sec = parseDuration(text, t.infinite);
            if (!sec) {
                badValue(t, text, std::string("expected a duration: 500ms, 10s, 2min, 1h; a number is seconds") + (t.infinite ? "; inf for no limit" : ""));
            }
            if (!std::isinf(*sec)) {
                checkRange(t, text, *sec);
            }
            return *sec;
        }
        case Type::Size: {
            const auto n = parseSize(text, t.unit);
            if (!n) {
                badValue(t, text, "expected a whole size: 16k, 1M, 1G (k = 1024), 16KiB");
            }
            checkRange(t, text, static_cast<double>(*n));
            return *n;
        }
        case Type::KeyValue: {
            const auto eq = text.find('=');
            if (eq == std::string::npos || eq == 0) {
                badValue(t, text, "expected KEY=VALUE");
            }
            std::string key = text.substr(0, eq);
            if (t.choices != nullptr && !t.choices->empty()) {
                bool found = false;
                for (const auto& c : *t.choices) {
                    if (lower(c) == lower(key)) {
                        key = c;  // the canonical spelling
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    Json extra = Json::object();
                    extra["choices"] = toJsonList(*t.choices);
                    const std::string close = suggest(key, *t.choices);
                    if (!close.empty()) {
                        extra["suggestion"] = close;
                    }
                    badValue(t, text, "'" + key + "' is not one of the keys" + (close.empty() ? std::string() : " (did you mean '" + close + "'?)"), extra);
                }
            }
            return key + "=" + text.substr(eq + 1);
        }
        case Type::Enum: {
            for (const auto& c : *t.choices) {
                if (lower(c) == lower(text)) {
                    return c;  // the canonical spelling
                }
            }
            Json extra = Json::object();
            extra["choices"] = toJsonList(*t.choices);
            const std::string close = suggest(text, *t.choices);
            if (!close.empty()) {
                extra["suggestion"] = close;
            }
            // the choices in the remedy: the text mode prints it as "hint:", as the old usage listed them
            std::string list;
            size_t shown = 0;
            for (const auto& c : *t.choices) {
                if (shown++ == 30) {
                    list += ", ...";
                    break;
                }
                list += (list.empty() ? "" : ", ") + c;
            }
            badValue(t, text, close.empty() ? "not one of the choices" : "not one of the choices (did you mean '" + close + "'?)", extra, "Choices: " + list);
        }
        case Type::String:
        case Type::Path:
            return text;
    }
    return text;
}

auto optionTarget(const OptionSpec& o, const std::string& form) -> Target {
    return Target{form, "option", o.name(), o.valueType(), &o.choiceList(), &o.valueRange(), o.unitName(), o.infiniteAllowed()};
}

class Parser {
   public:
    Parser(const ToolSpec& spec, int argc, char** argv) : m_spec(spec), m_argc(argc), m_argv(argv) {
        for (const auto& o : spec.options()) {
            m_forms.push_back("--" + o.name());
            if (o.shortLetter() != 0) {
                m_forms.push_back(std::string("-") + o.shortLetter());
            }
            for (const auto& a : o.aliases()) {
                m_forms.push_back(a);
            }
        }
        for (const auto& a : spec.actions()) {
            for (const auto& f : a.aliases()) {
                m_forms.push_back(f);
            }
        }
    }

    auto run() -> Values {
        try {
            for (m_i = 1; m_i < m_argc; ++m_i) {
                token(m_argv[m_i]);
            }
            finish();
        } catch (const CliError& e) {
            if (!e.error().remedy.empty()) {
                throw;
            }
            // every command-line error points to the help (printed as "hint:" in the text mode)
            Error error = e.error();
            error.remedy = "Run '" + m_spec.name() + " --help' for the options.";
            throw CliError(std::move(error));
        }
        return std::move(m_values);
    }

   private:
    auto isForm(const std::string& t) const -> bool { return std::find(m_forms.begin(), m_forms.end(), t) != m_forms.end(); }

    // The option of "--NAME": its name, or one of its long aliases ("--code-low" of code_low).
    auto findLong(const std::string& name) const -> const OptionSpec* {
        if (const OptionSpec* o = m_spec.findOption(name)) {
            return o;
        }
        const std::string form = "--" + name;
        for (const auto& o : m_spec.options()) {
            if (std::find(o.aliases().begin(), o.aliases().end(), form) != o.aliases().end()) {
                return &o;
            }
        }
        return nullptr;
    }

    [[noreturn]] auto unknown(const std::string& t) -> void {
        Json d = Json::object();
        d["option"] = t;
        const std::string close = suggest(t, m_forms);
        if (!close.empty()) {
            d["suggestion"] = close;
        }
        fail(Exit::Param, "Unknown option '" + t + "'" + (close.empty() ? "" : " (did you mean '" + close + "'?)"), d);
    }

    auto token(const std::string& t) -> void {
        if (m_afterSeparator) {
            m_positional.push_back(t);
            return;
        }
        if (t == "--") {
            m_afterSeparator = true;
            return;
        }
        for (const auto& a : m_spec.actions()) {
            if (std::find(a.aliases().begin(), a.aliases().end(), t) != a.aliases().end()) {
                if (m_action != nullptr && m_action != &a) {
                    Json d = Json::object();
                    d["actions"] = toJsonList({m_actionForm, t});
                    fail(Exit::Param, "Only one action at a time: '" + m_actionForm + "' and '" + t + "'", d);
                }
                m_action = &a;
                m_actionForm = t;
                if (a.deprecation()) {
                    m_values.addDeprecatedUse({t, *a.deprecation()});
                }
                return;
            }
        }
        for (const auto& o : m_spec.options()) {
            if (std::find(o.aliases().begin(), o.aliases().end(), t) != o.aliases().end()) {
                take(o, t, std::nullopt);
                return;
            }
        }
        if (t.size() > 2 && t[0] == '-' && t[1] == '-') {
            const auto eq = t.find('=');
            const std::string name = t.substr(2, eq == std::string::npos ? std::string::npos : eq - 2);
            const std::optional<std::string> value = eq == std::string::npos ? std::nullopt : std::optional(t.substr(eq + 1));
            if (const OptionSpec* o = findLong(name)) {
                take(*o, "--" + name, value);
                return;
            }
            if (name.rfind("no-", 0) == 0) {
                const OptionSpec* o = findLong(name.substr(3));
                if (o != nullptr && o->valueType() == Type::Bool) {
                    if (value) {
                        Json d = Json::object();
                        d["option"] = "--" + name;
                        fail(Exit::Param, "Option '--" + name + "' takes no value", d);
                    }
                    store(*o, "--" + name, false);
                    return;
                }
            }
            unknown(eq == std::string::npos ? t : t.substr(0, eq));
        }
        if (t.size() >= 2 && t[0] == '-' && !isNumberLike(t)) {
            const OptionSpec* o = nullptr;
            for (const auto& opt : m_spec.options()) {
                if (opt.shortLetter() != 0 && opt.shortLetter() == t[1]) {
                    o = &opt;
                }
            }
            if (o == nullptr) {
                unknown(t);
            }
            const std::string form = t.substr(0, 2);
            if (t.size() == 2) {
                take(*o, form, std::nullopt);
            } else if (t[2] == '=') {
                take(*o, form, t.substr(3));
            } else if (o->takesAttachedValue()) {
                take(*o, form, t.substr(2));
            } else {
                unknown(t);
            }
            return;
        }
        m_positional.push_back(t);
    }

    // An option met by one of its forms; the value attached, or from the next argument.
    auto take(const OptionSpec& o, const std::string& form, std::optional<std::string> value) -> void {
        if (!o.takesValue()) {
            if (value) {
                Json d = Json::object();
                d["option"] = form;
                fail(Exit::Param, "Option '" + form + "' takes no value", d);
            }
            store(o, form, true);
            return;
        }
        if (!value && o.valueType() == Type::Bool) {
            store(o, form, true);  // "--flag" of a Bool; never takes the next argument
            return;
        }
        if (!value) {
            const bool hasNext = m_i + 1 < m_argc;
            const std::string next = hasNext ? m_argv[m_i + 1] : "";
            if (!hasNext || (isForm(next) && !isNumberLike(next)) || next == "--") {
                Json d = Json::object();
                d["option"] = form;
                fail(Exit::Param, "Option '" + form + "' needs a value (" + o.valueLabel() + ")", d);
            }
            value = next;
            ++m_i;
        }
        store(o, form, convert(optionTarget(o, form), *value));
    }

    auto store(const OptionSpec& o, const std::string& form, Value value) -> void {
        if (m_values.isExplicit(o.name()) && !o.isRepeatable()) {
            Json d = Json::object();
            d["option"] = form;
            fail(Exit::Param, "Option '" + form + "' is given more than once", d);
        }
        if (o.deprecation() && !m_values.isExplicit(o.name())) {
            m_values.addDeprecatedUse({form, *o.deprecation()});
        }
        m_values.add(o.name(), std::move(value));
        m_formsUsed[o.name()] = form;
    }

    auto finish() -> void {
        if (m_action == nullptr) {
            for (const auto& a : m_spec.actions()) {
                if (a.defaultAction()) {
                    m_action = &a;
                }
            }
            m_actionForm.clear();
        }
        size_t next = 0;
        if (m_action != nullptr) {
            m_values.setAction(m_action->name(), m_actionForm);
            const std::string label = m_actionForm.empty() ? m_action->name() : m_actionForm;
            for (const auto& arg : m_action->args()) {
                const Target t{"argument " + arg.name + " of " + label, "argument", arg.name, arg.type, &arg.choices, &arg.range, "", false};
                if (arg.variadic) {
                    for (; next < m_positional.size(); ++next) {
                        m_values.add(arg.name, convert(t, m_positional[next]));
                    }
                } else if (next < m_positional.size()) {
                    m_values.add(arg.name, convert(t, m_positional[next++]));
                } else if (arg.required) {
                    Json d = Json::object();
                    d["action"] = label;
                    d["argument"] = arg.name;
                    fail(Exit::Param, "Missing argument " + arg.name + " of " + label, d);
                }
            }
        }
        std::vector<const OptionSpec*> positionalOptions;
        for (const auto& o : m_spec.options()) {
            if (o.positionalIndex()) {
                positionalOptions.push_back(&o);
            }
        }
        std::sort(positionalOptions.begin(), positionalOptions.end(), [](auto* a, auto* b) { return *a->positionalIndex() < *b->positionalIndex(); });
        for (const OptionSpec* o : positionalOptions) {
            if (next >= m_positional.size()) {
                break;
            }
            if (m_values.isExplicit(o->name())) {
                continue;  // given by name; the positional slot stays for the next one
            }
            store(*o, o->name(), convert(optionTarget(*o, o->name()), m_positional[next++]));
        }
        if (next < m_positional.size()) {
            Json d = Json::object();
            d["argument"] = m_positional[next];
            fail(Exit::Param, "Unexpected argument '" + m_positional[next] + "'", d);
        }
        for (const auto& o : m_spec.options()) {
            if (m_values.isExplicit(o.name())) {
                if (m_action != nullptr && m_action->restrictsOptions() && !o.isStandard() &&
                    std::find(m_action->options().begin(), m_action->options().end(), o.name()) == m_action->options().end()) {
                    Json d = Json::object();
                    d["option"] = m_formsUsed[o.name()];
                    d["action"] = m_actionForm.empty() ? m_action->name() : m_actionForm;
                    fail(Exit::Param, "Option '" + m_formsUsed[o.name()] + "' does not apply to " + d["action"].asString(), d);
                }
            } else if (o.isRequired()) {
                Json d = Json::object();
                d["option"] = "--" + o.name();
                fail(Exit::Param, "Missing required option --" + o.name(), d);
            } else if (!std::holds_alternative<std::monostate>(o.defaultValue())) {
                m_values.setDefault(o.name(), normalizedDefault(o));
            }
        }
        for (const auto& o : m_spec.options()) {
            if (!m_values.isExplicit(o.name())) {
                continue;
            }
            for (const auto& r : o.requiredOptions()) {
                if (!m_values.isExplicit(r)) {
                    Json d = Json::object();
                    d["option"] = m_formsUsed[o.name()];
                    d["requires"] = "--" + r;
                    fail(Exit::Param, "Option '" + m_formsUsed[o.name()] + "' needs --" + r, d);
                }
            }
            for (const auto& c : o.conflictingOptions()) {
                if (m_values.isExplicit(c)) {
                    Json d = Json::object();
                    d["option"] = m_formsUsed[o.name()];
                    d["conflicts"] = m_formsUsed[c];
                    fail(Exit::Param, "Options '" + m_formsUsed[o.name()] + "' and '" + m_formsUsed[c] + "' can not be used together", d);
                }
            }
        }
    }

    const ToolSpec& m_spec;
    int m_argc;
    char** m_argv;
    int m_i = 1;
    bool m_afterSeparator = false;
    const ActionSpec* m_action = nullptr;
    std::string m_actionForm;
    std::vector<std::string> m_positional;
    std::vector<std::string> m_forms;
    std::map<std::string, std::string> m_formsUsed;
    Values m_values;
};

}  // namespace

auto normalizedDefault(const OptionSpec& o) -> Value {
    const Value& v = o.defaultValue();
    const auto* text = std::get_if<std::string>(&v);
    if (text == nullptr) {
        return v;
    }
    switch (o.valueType()) {
        case Type::Duration:
            if (const auto sec = parseDuration(*text, o.infiniteAllowed())) {
                return *sec;
            }
            break;
        case Type::Size:
            if (const auto n = parseSize(*text, o.unitName())) {
                return *n;
            }
            break;
        default:
            break;
    }
    return v;
}

auto requireInRange(std::string_view option, double value, const Range& range, std::string_view why) -> void {
    if (value >= range.min && value <= range.max) {
        return;
    }
    const std::string text = valueToString(Value(value));
    Json d = Json::object();
    d["option"] = std::string(option);
    d["value"] = text;
    d["range"]["min"] = range.min;
    d["range"]["max"] = range.max;
    std::string message = "Value " + text + " of --" + std::string(option) + " is out of range [" + valueToString(range.min) + ".." + valueToString(range.max) + "]";
    if (!why.empty()) {
        message += " " + std::string(why);
        d["why"] = std::string(why);
    }
    fail(Exit::Range, message, d);
}

auto parse(const ToolSpec& spec, int argc, char** argv) -> Values {
    return Parser(spec, argc, argv).run();
}

}  // namespace rp::cli
