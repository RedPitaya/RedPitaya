/**
 * @brief The option table of a console tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/spec.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <map>
#include <set>
#include <utility>

#include "rp-cli/units.h"

namespace rp::cli {

auto typeName(Type type) -> const char* {
    switch (type) {
        case Type::Flag:
            return "flag";
        case Type::Bool:
            return "bool";
        case Type::Int:
            return "int";
        case Type::UInt:
            return "uint";
        case Type::Float:
            return "float";
        case Type::String:
            return "string";
        case Type::Enum:
            return "enum";
        case Type::Path:
            return "path";
        case Type::Duration:
            return "duration";
        case Type::Size:
            return "size";
        case Type::KeyValue:
            return "key_value";
    }
    return "unknown";
}

auto kindName(Kind kind) -> const char* {
    switch (kind) {
        case Kind::Read:
            return "read";
        case Kind::Configure:
            return "configure";
        case Kind::Destructive:
            return "destructive";
    }
    return "unknown";
}

auto valueToString(const Value& value) -> std::string {
    if (std::holds_alternative<bool>(value)) {
        return std::get<bool>(value) ? "true" : "false";
    }
    if (std::holds_alternative<int64_t>(value)) {
        return std::to_string(std::get<int64_t>(value));
    }
    if (std::holds_alternative<uint64_t>(value)) {
        return std::to_string(std::get<uint64_t>(value));
    }
    if (std::holds_alternative<double>(value)) {
        // shortest exact digits, positional in the JavaScript range as in the JSON output:
        // 50000000, not 5e+07 (frequencies in Hz are the common case)
        const double d = std::get<double>(value);
        const double magnitude = std::fabs(d);
        const auto format = (magnitude == 0.0 || (magnitude >= 1e-6 && magnitude < 1e21)) ? std::chars_format::fixed : std::chars_format::scientific;
        char buffer[400];
        const auto r = std::to_chars(buffer, buffer + sizeof(buffer), d, format);
        return std::string(buffer, r.ptr);
    }
    if (std::holds_alternative<std::string>(value)) {
        return std::get<std::string>(value);
    }
    return "";
}

// OptionSpec

OptionSpec::OptionSpec(std::string name) : m_name(std::move(name)) {}

auto OptionSpec::shortName(char letter) -> OptionSpec& {
    m_short = letter;
    return *this;
}
auto OptionSpec::type(Type type) -> OptionSpec& {
    m_type = type;
    return *this;
}
auto OptionSpec::unit(std::string unit) -> OptionSpec& {
    m_unit = std::move(unit);
    return *this;
}
auto OptionSpec::range(Range range) -> OptionSpec& {
    m_range = range;
    return *this;
}
auto OptionSpec::range(std::optional<Range> range) -> OptionSpec& {
    m_range = range;
    return *this;
}
auto OptionSpec::allowInfinite() -> OptionSpec& {
    m_infinite = true;
    return *this;
}
auto OptionSpec::requiresOption(std::string option) -> OptionSpec& {
    m_requires.push_back(std::move(option));
    return *this;
}
auto OptionSpec::conflictsWith(std::string option) -> OptionSpec& {
    m_conflicts.push_back(std::move(option));
    return *this;
}
auto OptionSpec::choices(std::vector<std::string> choices) -> OptionSpec& {
    m_choices = std::move(choices);
    return *this;
}
auto OptionSpec::def(Value value) -> OptionSpec& {
    m_default = std::move(value);
    return *this;
}
auto OptionSpec::required() -> OptionSpec& {
    m_required = true;
    return *this;
}
auto OptionSpec::repeatable() -> OptionSpec& {
    m_repeatable = true;
    return *this;
}
auto OptionSpec::positional(int index) -> OptionSpec& {
    m_positional = index;
    return *this;
}
auto OptionSpec::alias(std::string form) -> OptionSpec& {
    m_aliases.push_back(std::move(form));
    return *this;
}
auto OptionSpec::attachedValue() -> OptionSpec& {
    m_attached = true;
    return *this;
}
auto OptionSpec::kind(Kind kind) -> OptionSpec& {
    m_kind = kind;
    return *this;
}
auto OptionSpec::group(std::string group) -> OptionSpec& {
    m_group = std::move(group);
    return *this;
}
auto OptionSpec::help(std::string text) -> OptionSpec& {
    m_help = std::move(text);
    return *this;
}
auto OptionSpec::valueName(std::string name) -> OptionSpec& {
    m_valueName = std::move(name);
    return *this;
}
auto OptionSpec::hidden() -> OptionSpec& {
    m_hidden = true;
    return *this;
}
auto OptionSpec::standard() -> OptionSpec& {
    m_standard = true;
    return *this;
}
auto OptionSpec::deprecated(Deprecation info) -> OptionSpec& {
    m_deprecation = std::move(info);
    return *this;
}

auto OptionSpec::valueLabel() const -> std::string {
    if (!m_valueName.empty()) {
        return m_valueName;
    }
    switch (m_type) {
        case Type::Flag:
            return "";
        case Type::Bool:
            return "BOOL";
        case Type::Int:
        case Type::UInt:
            return "N";
        case Type::Float:
            return "X";
        case Type::Enum:
            return "CHOICE";
        case Type::Path:
            return "PATH";
        case Type::String:
            return "TEXT";
        case Type::Duration:
            return "TIME";
        case Type::Size:
            return "SIZE";
        case Type::KeyValue:
            return "KEY=VALUE";
    }
    return "VALUE";
}

// ActionSpec

ActionSpec::ActionSpec(std::string name) : m_name(std::move(name)) {}

auto ActionSpec::alias(std::string form) -> ActionSpec& {
    m_aliases.push_back(std::move(form));
    return *this;
}
auto ActionSpec::arg(std::string name, Type type, std::string help) -> ActionSpec& {
    m_args.push_back(ArgSpec{std::move(name), type, std::move(help), true, false, {}, {}});
    return *this;
}
auto ActionSpec::optionalArg(std::string name, Type type, std::string help) -> ActionSpec& {
    m_args.push_back(ArgSpec{std::move(name), type, std::move(help), false, false, {}, {}});
    return *this;
}
auto ActionSpec::variadicArg(std::string name, Type type, std::string help) -> ActionSpec& {
    m_args.push_back(ArgSpec{std::move(name), type, std::move(help), false, true, {}, {}});
    return *this;
}
auto ActionSpec::argChoices(std::vector<std::string> choices) -> ActionSpec& {
    if (!m_args.empty()) {
        m_args.back().choices = std::move(choices);
    }
    return *this;
}
auto ActionSpec::argRange(Range range) -> ActionSpec& {
    return argRange(std::optional<Range>(range));
}
auto ActionSpec::argRange(std::optional<Range> range) -> ActionSpec& {
    if (!m_args.empty()) {
        m_args.back().range = range;
    }
    return *this;
}
auto ActionSpec::option(std::string name) -> ActionSpec& {
    m_options.push_back(std::move(name));
    m_restricted = true;
    return *this;
}
auto ActionSpec::noOptions() -> ActionSpec& {
    m_restricted = true;
    return *this;
}
auto ActionSpec::kind(Kind kind) -> ActionSpec& {
    m_kind = kind;
    return *this;
}
auto ActionSpec::help(std::string text) -> ActionSpec& {
    m_help = std::move(text);
    return *this;
}
auto ActionSpec::isDefault(bool jsonOnly) -> ActionSpec& {
    m_default = true;
    m_defaultJsonOnly = jsonOnly;
    return *this;
}
auto ActionSpec::deprecated(Deprecation info) -> ActionSpec& {
    m_deprecation = std::move(info);
    return *this;
}

// ToolSpec

ToolSpec::ToolSpec(std::string name, std::string summary) : m_name(std::move(name)), m_summary(std::move(summary)) {}

auto ToolSpec::description(std::string text) -> ToolSpec& {
    m_description = std::move(text);
    return *this;
}

auto ToolSpec::usageLine(std::string line) -> ToolSpec& {
    m_usage = std::move(line);
    return *this;
}

auto ToolSpec::field(std::string path, FieldType type, std::string help) -> FieldDecl {
    ResultField f;
    f.path = std::move(path);
    f.type = type;
    f.help = std::move(help);
    m_resultFields.push_back(std::move(f));
    return FieldDecl(*this, m_resultFields.size() - 1);
}

auto ToolSpec::FieldDecl::unit(std::string unit) -> FieldDecl& {
    m_spec.m_resultFields[m_index].unit = std::move(unit);
    return *this;
}

auto ToolSpec::FieldDecl::action(std::string action) -> FieldDecl& {
    m_spec.m_resultFields[m_index].action = std::move(action);
    return *this;
}

auto ToolSpec::FieldDecl::nullable() -> FieldDecl& {
    m_spec.m_resultFields[m_index].nullable = true;
    return *this;
}

auto ToolSpec::fieldAt(FieldRef ref) const -> const ResultField& {
    return m_resultFields.at(ref.index());
}

auto ToolSpec::example(Example example) -> ToolSpec& {
    m_examples.push_back(std::move(example));
    return *this;
}

auto ToolSpec::addTimeoutOption(std::string def) -> ToolSpec& {
    option("timeout")
        .type(Type::Duration)
        .allowInfinite()
        .def(std::move(def))
        .help("How long to wait before giving up with E_TIMEOUT: 500ms, 10s, 2min");
    return *this;
}

auto ToolSpec::boardModel(BoardModel model) -> ToolSpec& {
    m_model = std::move(model);
    m_modelProblem.clear();
    return *this;
}

auto ToolSpec::boardModelUnknown(std::string reason) -> ToolSpec& {
    m_model.reset();
    m_modelProblem = reason.empty() ? std::string("the board model could not be read") : std::move(reason);
    return *this;
}

auto ToolSpec::exitCodes(std::vector<Exit> codes) -> ToolSpec& {
    m_exitCodes = std::move(codes);
    return *this;
}

auto ToolSpec::allExitCodes() const -> std::vector<Exit> {
    // run() itself can end with these: success, an old nonzero code in JSON mode, a command-line
    // error, an internal error, an unwritable stdout, a signal
    std::vector<Exit> codes = {Exit::Ok, Exit::Generic, Exit::Param, Exit::Range, Exit::Internal, Exit::Io, Exit::Interrupted};
    for (const Exit c : m_exitCodes) {
        if (std::find(codes.begin(), codes.end(), c) == codes.end()) {
            codes.push_back(c);
        }
    }
    std::sort(codes.begin(), codes.end(), [](Exit a, Exit b) { return toInt(a) < toInt(b); });
    return codes;
}

auto ToolSpec::option(std::string name) -> OptionSpec& {
    m_options.emplace_back(std::move(name));
    return m_options.back();
}

auto ToolSpec::action(std::string name) -> ActionSpec& {
    m_actions.emplace_back(std::move(name));
    return m_actions.back();
}

auto ToolSpec::findOption(const std::string& name) const -> const OptionSpec* {
    for (const auto& o : m_options) {
        if (o.name() == name) {
            return &o;
        }
    }
    return nullptr;
}

auto ToolSpec::findAction(const std::string& name) const -> const ActionSpec* {
    for (const auto& a : m_actions) {
        if (a.name() == name) {
            return &a;
        }
    }
    return nullptr;
}

auto ToolSpec::hasStandard(const std::string& name) const -> bool {
    const OptionSpec* o = findOption(name);
    return o != nullptr && o->isStandard();
}

auto ToolSpec::addStandardOptions() -> ToolSpec& {
    // the short "-h" only if no option and no action of the tool uses it
    bool hTaken = false;
    for (const auto& o : m_options) {
        hTaken = hTaken || o.shortLetter() == 'h' || std::find(o.aliases().begin(), o.aliases().end(), "-h") != o.aliases().end();
    }
    for (const auto& a : m_actions) {
        hTaken = hTaken || std::find(a.aliases().begin(), a.aliases().end(), "-h") != a.aliases().end();
    }
    const auto add = [&](const char* name, const char* help) -> OptionSpec* {
        if (findOption(name) != nullptr) {
            return nullptr;  // the tool's own option of this name wins
        }
        return &option(name).standard().group("Output").help(help);
    };
    if (auto* o = add("help", "Show this help and exit"); o != nullptr && !hTaken) {
        o->shortName('h');
    }
    add("version", "Show the version and exit");
    add("describe", "Print the description of the tool as JSON and exit");
    add("json", "Print the result as one JSON line (rp-cli/1 envelope)");
    add("quiet", "Print no informational messages on stderr");
    add("verbose", "Print debug messages on stderr");
    return *this;
}

namespace {

auto isNumeric(Type type) -> bool {
    return type == Type::Int || type == Type::UInt || type == Type::Float || type == Type::Duration || type == Type::Size;
}

// Names go into JSON (--describe, details) and into "--name": lowercase letters, digits, '_' and '-'.
auto validName(const std::string& name) -> bool {
    if (name.empty() || !(std::islower(static_cast<unsigned char>(name[0])) || std::isdigit(static_cast<unsigned char>(name[0])))) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::islower(c) || std::isdigit(c) || c == '_' || c == '-'; });
}

// A command-line form: "-x", "-sdac", "--name"; not "-" (stdin by convention) or "--" (end of options).
auto validForm(const std::string& form) -> bool {
    if (form.size() < 2 || form[0] != '-' || form == "--") {
        return false;
    }
    return std::none_of(form.begin(), form.end(), [](unsigned char c) { return std::isspace(c) || c == '='; });
}

auto defaultFits(const OptionSpec& o) -> std::string {
    const Value& v = o.defaultValue();
    if (std::holds_alternative<std::monostate>(v)) {
        return "";
    }
    double number = 0;
    bool numeric = false;
    switch (o.valueType()) {
        case Type::Flag:
            return "a flag has no default";
        case Type::Bool:
            return std::holds_alternative<bool>(v) ? "" : "default is not a bool";
        case Type::Int:
            if (!std::holds_alternative<int64_t>(v)) {
                return "default is not an int";
            }
            number = static_cast<double>(std::get<int64_t>(v));
            numeric = true;
            break;
        case Type::UInt:
            if (!std::holds_alternative<uint64_t>(v)) {
                return "default is not a uint";
            }
            number = static_cast<double>(std::get<uint64_t>(v));
            numeric = true;
            break;
        case Type::Float:
            if (!std::holds_alternative<double>(v)) {
                return "default is not a float";
            }
            number = std::get<double>(v);
            numeric = true;
            break;
        case Type::Enum:
            if (!std::holds_alternative<std::string>(v)) {
                return "default is not a string";
            }
            if (std::find(o.choiceList().begin(), o.choiceList().end(), std::get<std::string>(v)) == o.choiceList().end()) {
                return "default is not one of the choices";
            }
            return "";
        case Type::String:
        case Type::Path:
            return std::holds_alternative<std::string>(v) ? "" : "default is not a string";
        case Type::Duration: {
            // seconds as a number, or a text like "5s"
            std::optional<double> sec;
            if (const auto* d = std::get_if<double>(&v)) {
                sec = *d;
            } else if (const auto* t = std::get_if<std::string>(&v)) {
                sec = parseDuration(*t, o.infiniteAllowed());
            }
            if (!sec || *sec < 0 || (std::isinf(*sec) && !o.infiniteAllowed())) {
                return "default is not a duration";
            }
            number = *sec;
            numeric = !std::isinf(*sec);
            break;
        }
        case Type::Size: {
            std::optional<uint64_t> n;
            if (const auto* u = std::get_if<uint64_t>(&v)) {
                n = *u;
            } else if (const auto* t = std::get_if<std::string>(&v)) {
                n = parseSize(*t, o.unitName());
            }
            if (!n) {
                return "default is not a size";
            }
            number = static_cast<double>(*n);
            numeric = true;
            break;
        }
        case Type::KeyValue: {
            const auto* t = std::get_if<std::string>(&v);
            return t != nullptr && t->find('=') != std::string::npos && t->find('=') > 0 ? "" : "default is not KEY=VALUE";
        }
    }
    if (numeric && o.valueRange() && (number < o.valueRange()->min || number > o.valueRange()->max)) {
        return "default is out of range";
    }
    return "";
}

}  // namespace

auto ToolSpec::validate() const -> std::vector<std::string> {
    std::vector<std::string> problems;
    std::map<std::string, std::string> forms;  // command-line form -> owner
    const auto claim = [&](const std::string& form, const std::string& owner) {
        const auto [it, inserted] = forms.emplace(form, owner);
        if (!inserted) {
            problems.push_back("form '" + form + "' of " + owner + " is already used by " + it->second);
        }
    };
    std::set<std::string> names;
    std::set<int> positions;
    for (const auto& o : m_options) {
        const std::string owner = "option '" + o.name() + "'";
        if (!validName(o.name())) {
            problems.push_back(owner + ": the name must be lowercase letters, digits, '_' and '-'");
        }
        if (!names.insert(o.name()).second) {
            problems.push_back("duplicate " + owner);
        }
        claim("--" + o.name(), owner);
        if (o.valueType() == Type::Bool) {
            claim("--no-" + o.name(), owner);
        }
        if (o.shortLetter() != 0) {
            claim(std::string("-") + o.shortLetter(), owner);
        }
        if (o.shortLetter() != 0 && !std::isalnum(static_cast<unsigned char>(o.shortLetter()))) {
            problems.push_back(owner + ": the short name must be a letter or a digit");
        }
        for (const auto& a : o.aliases()) {
            if (!validForm(a)) {
                problems.push_back("alias '" + a + "' of " + owner + " is not a form like -x, -name or --name");
            }
            claim(a, owner);
        }
        if (o.helpText().empty() && !o.isHidden()) {
            problems.push_back(owner + " has no help");
        }
        if (!o.choiceList().empty() && o.valueType() != Type::Enum && o.valueType() != Type::KeyValue) {
            problems.push_back(owner + " has choices but is not an Enum or a KeyValue");
        }
        if (o.infiniteAllowed() && o.valueType() != Type::Duration) {
            problems.push_back(owner + " allows infinite but is not a Duration");
        }
        for (const auto& r : o.requiredOptions()) {
            if (findOption(r) == nullptr || r == o.name()) {
                problems.push_back(owner + " requires an unknown option '" + r + "'");
            }
        }
        for (const auto& c : o.conflictingOptions()) {
            if (findOption(c) == nullptr || c == o.name()) {
                problems.push_back(owner + " conflicts with an unknown option '" + c + "'");
            }
        }
        if (o.valueType() == Type::Enum && o.choiceList().empty()) {
            problems.push_back(owner + " is an Enum without choices");
        }
        if (o.valueRange() && !isNumeric(o.valueType())) {
            problems.push_back(owner + " has a range but is not numeric");
        }
        if (o.valueRange() && o.valueRange()->min > o.valueRange()->max) {
            problems.push_back(owner + " has min > max");
        }
        if (!o.takesValue() && (o.isRequired() || o.positionalIndex() || o.takesAttachedValue() || o.isRepeatable())) {
            problems.push_back(owner + " is a flag: it can not be required, positional, repeatable or take an attached value");
        }
        if (o.takesAttachedValue() && o.shortLetter() == 0) {
            problems.push_back(owner + " takes an attached value but has no short name");
        }
        if (const auto p = o.positionalIndex()) {
            if (*p < 0 || !positions.insert(*p).second) {
                problems.push_back(owner + " has a bad or duplicate positional index " + std::to_string(*p));
            }
        }
        if (const auto why = defaultFits(o); !why.empty()) {
            problems.push_back(owner + ": " + why);
        }
    }
    int expected = 0;
    for (const int p : positions) {
        if (p != expected++) {
            problems.push_back("positional indices have a gap before " + std::to_string(p));
            break;
        }
    }
    int defaults = 0;
    std::set<std::string> actionNames;
    for (const auto& a : m_actions) {
        const std::string owner = "action '" + a.name() + "'";
        if (!validName(a.name())) {
            problems.push_back(owner + ": the name must be lowercase letters, digits, '_' and '-'");
        }
        if (!actionNames.insert(a.name()).second) {
            problems.push_back("duplicate " + owner);
        }
        if (a.aliases().empty()) {
            problems.push_back(owner + " has no command-line form");
        }
        for (const auto& f : a.aliases()) {
            if (!validForm(f)) {
                problems.push_back("form '" + f + "' of " + owner + " is not a form like -x, -name or --name");
            }
            claim(f, owner);
        }
        if (a.helpText().empty()) {
            problems.push_back(owner + " has no help");
        }
        defaults += a.defaultAction() ? 1 : 0;
        bool optionalSeen = false;
        for (size_t i = 0; i < a.args().size(); ++i) {
            const auto& arg = a.args()[i];
            if (arg.required && optionalSeen) {
                problems.push_back(owner + ": required argument '" + arg.name + "' after an optional one");
            }
            optionalSeen = optionalSeen || !arg.required;
            if (arg.variadic && i + 1 != a.args().size()) {
                problems.push_back(owner + ": variadic argument '" + arg.name + "' is not the last one");
            }
            if (arg.type == Type::Flag) {
                problems.push_back(owner + ": argument '" + arg.name + "' can not be a flag");
            }
            if (arg.type == Type::Enum && arg.choices.empty()) {
                problems.push_back(owner + ": argument '" + arg.name + "' is an Enum without choices");
            }
        }
        for (const auto& name : a.options()) {
            if (findOption(name) == nullptr) {
                problems.push_back(owner + " allows the unknown option '" + name + "'");
            }
        }
        if (a.defaultAction() && !a.args().empty() && a.args().front().required) {
            problems.push_back(owner + " is the default action but needs arguments");
        }
    }
    if (defaults > 1) {
        problems.push_back("more than one default action");
    }
    std::set<std::string> fieldKeys;
    for (const auto& f : m_resultFields) {
        const std::string owner = "result field '" + f.path + "'";
        if (!validFieldPath(f.path)) {
            problems.push_back(owner + ": the path must be names of lowercase letters, digits and '_', separated by '.', arrays as 'name[]'");
        }
        if (!f.action.empty() && findAction(f.action) == nullptr) {
            problems.push_back(owner + " names the unknown action '" + f.action + "'");
        }
        if (!fieldKeys.insert(f.action + "|" + f.path).second) {
            problems.push_back("duplicate " + owner);
        }
        if (f.help.empty()) {
            problems.push_back(owner + " has no help");
        }
    }
    // a field of every action and a field of one action with the same path would clash
    for (const auto& f : m_resultFields) {
        if (f.action.empty()) {
            for (const auto& g : m_resultFields) {
                if (!g.action.empty() && g.path == f.path) {
                    problems.push_back("result field '" + f.path + "' is declared for every action and for '" + g.action + "'");
                }
            }
        }
    }
    for (const auto& e : m_examples) {
        if (e.help.empty()) {
            problems.push_back("example '" + e.args + "' has no help");
        }
    }
    return problems;
}

}  // namespace rp::cli
