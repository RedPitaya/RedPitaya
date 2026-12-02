/**
 * @brief --help and --version made from the option table.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/help.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <sstream>
#include <vector>

#include "rp-cli/parse.h"
#include "rp-cli/units.h"
#include "rp-cli/version.h"

namespace rp::cli {

namespace {

auto columns(int width) -> int {
    if (width <= 0) {
        width = 80;
        if (const char* c = std::getenv("COLUMNS")) {
            const int n = std::atoi(c);
            if (n > 0) {
                width = n;
            }
        }
    }
    return std::max(width, 40);
}

// Words of `text` on lines of at most `width` characters, each line after the first indented.
auto wrap(const std::string& text, size_t width, size_t indent) -> std::vector<std::string> {
    std::vector<std::string> lines;
    std::istringstream words(text);
    std::string word;
    std::string line;
    while (words >> word) {
        if (!line.empty() && line.size() + 1 + word.size() > width) {
            lines.push_back(line);
            line.clear();
        }
        line += (line.empty() ? "" : " ") + word;
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    if (lines.empty()) {
        lines.emplace_back();
    }
    for (size_t i = 1; i < lines.size(); ++i) {
        lines[i] = std::string(indent, ' ') + lines[i];
    }
    return lines;
}

auto join(const std::vector<std::string>& list, const char* separator) -> std::string {
    std::string s;
    for (const auto& item : list) {
        s += (s.empty() ? "" : separator) + item;
    }
    return s;
}

auto numberText(double v) -> std::string {
    return valueToString(v);
}

auto optionForms(const OptionSpec& o, bool anyShort) -> std::string {
    std::vector<std::string> forms;
    if (o.shortLetter() != 0) {
        forms.push_back(std::string("-") + o.shortLetter());
    }
    forms.push_back("--" + o.name());
    for (const auto& a : o.aliases()) {
        forms.push_back(a);
    }
    std::string s = join(forms, ", ");
    if (anyShort && o.shortLetter() == 0) {
        s = "    " + s;  // "-h, --help" / "    --json": the long names in one column
    }
    if (o.takesValue() && o.valueType() != Type::Bool) {
        s += " " + o.valueLabel();
    }
    return s;
}

// A bound in --help: "62.5M" for a large or tiny number of a numeric option with a unit, "5s" for
// a duration, as written otherwise ("86400", "16384").
auto boundText(const OptionSpec& o, double v) -> std::string {
    if (o.valueType() == Type::Duration) {
        return formatDuration(v);
    }
    const double a = std::fabs(v);
    const bool si = (o.valueType() == Type::Float || o.valueType() == Type::Int || o.valueType() == Type::UInt) && !o.unitName().empty();
    if (si && (a >= 1e5 || (a > 0 && a < 1e-2))) {
        return formatSi(v);
    }
    return numberText(v);
}

auto optionDetails(const OptionSpec& o) -> std::string {
    std::string s = o.helpText();
    if (o.valueRange()) {
        s += " [" + boundText(o, o.valueRange()->min) + ".." + boundText(o, o.valueRange()->max) + "]";
    }
    if (!o.unitName().empty()) {
        s += " (" + o.unitName() + ")";
    }
    if (!o.choiceList().empty()) {
        s += ". " + o.valueLabel() + ": " + join(o.choiceList(), ", ");
    }
    if (!std::holds_alternative<std::monostate>(o.defaultValue())) {
        const Value d = normalizedDefault(o);
        s += ". Default: " + (o.valueType() == Type::Duration && std::holds_alternative<double>(d) ? formatDuration(std::get<double>(d)) : valueToString(d));
    }
    if (o.valueType() == Type::Duration && o.infiniteAllowed()) {
        s += ". inf: no limit";
    }
    for (const auto& r : o.requiredOptions()) {
        s += ". Needs --" + r;
    }
    for (const auto& c : o.conflictingOptions()) {
        s += ". Not with --" + c;
    }
    if (o.positionalIndex()) {
        s += ". Also as positional argument " + std::to_string(*o.positionalIndex() + 1);
    }
    if (o.isRequired()) {
        s += ". Required";
    }
    if (o.valueType() == Type::Bool) {
        s += ". --no-" + o.name() + " for false";
    }
    if (o.kindOf() == Kind::Destructive) {
        s += ". Changes the board";
    }
    return s;
}

auto actionForms(const ActionSpec& a) -> std::string {
    std::string s = join(a.aliases(), ", ");
    for (const auto& arg : a.args()) {
        std::string label = arg.name;
        std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (arg.variadic) {
            label += "...";
        }
        s += " " + (arg.required ? label : "[" + label + "]");
    }
    return s;
}

auto actionDetails(const ActionSpec& a) -> std::string {
    std::string s = a.helpText();
    if (a.defaultAction()) {
        s += a.defaultOnlyWithJson() ? " (default with --json)" : " (default)";
    }
    for (const auto& arg : a.args()) {
        std::string label = arg.name;
        std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (!arg.choices.empty()) {
            s += ". " + label + ": " + join(arg.choices, ", ");
        } else if (!arg.help.empty()) {
            s += ". " + label + ": " + arg.help;
        }
        if (arg.range) {
            s += " [" + numberText(arg.range->min) + ".." + numberText(arg.range->max) + "]";
        }
    }
    if (a.kindOf() == Kind::Destructive) {
        s += ". Changes the board";
    }
    return s;
}

struct Row {
    std::string left;
    std::string right;
};

// The description column for all sections: after the widest forms (at most 28), or, on a narrow
// terminal, every description on its own lines under its forms (left 8).
auto descriptionColumn(const std::vector<std::vector<Row>>& sections, int width) -> size_t {
    size_t left = 0;
    for (const auto& rows : sections) {
        for (const auto& r : rows) {
            left = std::max(left, r.left.size());
        }
    }
    left = std::min<size_t>(left, 28) + 4;  // "  " + column + "  "
    return static_cast<size_t>(width) < left + 24 ? 8 : left;
}

auto renderRows(std::ostringstream& out, const std::vector<Row>& rows, int width, size_t left) -> void {
    const bool stacked = left == 8;
    const size_t rightWidth = static_cast<size_t>(width) - left;
    for (const auto& r : rows) {
        const std::string head = "  " + r.left;
        const auto lines = wrap(r.right, rightWidth, left);
        if (stacked || head.size() + 2 > left) {
            out << head << "\n" << std::string(left, ' ') << lines.front() << "\n";
        } else {
            out << head << std::string(left - head.size(), ' ') << lines.front() << "\n";
        }
        for (size_t i = 1; i < lines.size(); ++i) {
            out << lines[i] << "\n";
        }
    }
}

auto autoUsage(const ToolSpec& spec) -> std::string {
    std::string s = spec.name();
    if (!spec.actions().empty()) {
        s += " [ACTION]";
    }
    s += " [OPTIONS]";
    std::vector<const OptionSpec*> positional;
    for (const auto& o : spec.options()) {
        if (o.positionalIndex() && !o.isHidden()) {
            positional.push_back(&o);
        }
    }
    std::sort(positional.begin(), positional.end(), [](auto* a, auto* b) { return *a->positionalIndex() < *b->positionalIndex(); });
    for (const auto* o : positional) {
        std::string label = o->name();
        std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        s += " " + (o->isRequired() ? label : "[" + label + "]");
    }
    return s;
}

}  // namespace

auto renderHelp(const ToolSpec& spec, int width) -> std::string {
    const int w = columns(width);
    std::ostringstream out;
    out << "Usage: " << (spec.usage().empty() ? autoUsage(spec) : spec.usage()) << "\n\n";
    for (const auto& line : wrap(spec.summary(), static_cast<size_t>(w), 0)) {
        out << line << "\n";
    }
    if (!spec.descriptionText().empty()) {
        out << "\n";
        for (const auto& line : wrap(spec.descriptionText(), static_cast<size_t>(w), 0)) {
            out << line << "\n";
        }
    }
    std::string modelNote;
    if (spec.model()) {
        modelNote = "Ranges and choices for " + spec.model()->name + ".";
    } else if (!spec.modelProblem().empty()) {
        modelNote = "Ranges of the board model are not shown: " + spec.modelProblem() + ".";
    }
    if (!modelNote.empty()) {
        out << "\n";
        for (const auto& line : wrap(modelNote, static_cast<size_t>(w), 0)) {
            out << line << "\n";
        }
    }
    bool anyShort = false;
    for (const auto& o : spec.options()) {
        anyShort = anyShort || (o.shortLetter() != 0 && !o.isHidden());
    }
    // sections: the actions, then the options by group in the order the groups first appear,
    // the standard ones ("Output") last
    std::vector<std::string> titles;
    std::vector<std::vector<Row>> sections;
    if (!spec.actions().empty()) {
        std::vector<Row> rows;
        for (const auto& a : spec.actions()) {
            rows.push_back({actionForms(a), actionDetails(a)});
        }
        titles.emplace_back("Actions");
        sections.push_back(std::move(rows));
    }
    std::vector<std::string> groups;
    for (const auto& o : spec.options()) {
        if (!o.isHidden() && std::find(groups.begin(), groups.end(), o.groupName()) == groups.end()) {
            groups.push_back(o.groupName());
        }
    }
    std::stable_partition(groups.begin(), groups.end(), [](const std::string& g) { return g != "Output"; });
    for (const auto& g : groups) {
        std::vector<Row> rows;
        for (const auto& o : spec.options()) {
            if (!o.isHidden() && o.groupName() == g) {
                rows.push_back({optionForms(o, anyShort), optionDetails(o)});
            }
        }
        titles.push_back(g.empty() ? "Options" : g);
        sections.push_back(std::move(rows));
    }
    const size_t left = descriptionColumn(sections, w);
    for (size_t i = 0; i < sections.size(); ++i) {
        out << "\n" << titles[i] << ":\n";
        renderRows(out, sections[i], w, left);
    }
    return out.str();
}

auto renderVersion(const ToolSpec& spec) -> std::string {
    return spec.name() + " " + buildVersion() + "-" + buildRevision();
}

auto versionJson(const ToolSpec& spec) -> Json {
    Json v = Json::object();
    v["tool"] = spec.name();
    v["version"] = buildVersion();
    v["revision"] = buildRevision();
    return v;
}

}  // namespace rp::cli
