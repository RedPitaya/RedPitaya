/**
 * @brief The naming rules of the option tables.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/lint.h"

#include <sstream>

#include "rp-cli/parse.h"

namespace rp::cli {

namespace {

struct UnitRule {
    const char* unit;
    const char* suffix;
};

// Units in use or expected in the tools; a new unit needs a line here.
constexpr UnitRule kUnits[] = {
    {"Hz", "hz"},   {"kHz", "khz"}, {"MHz", "mhz"}, {"V", "v"},     {"mV", "mv"},     {"Vpp", "vpp"},
    {"A", "a"},     {"mA", "ma"},   {"W", "w"},     {"Ohm", "ohm"}, {"s", "s"},       {"ms", "ms"},
    {"us", "us"},   {"ns", "ns"},   {"bit", "bits"}, {"B", "bytes"}, {"kB", "kb"},    {"MB", "mb"},
    {"samples", "samples"},         {"%", "pct"},   {"dB", "db"},   {"deg", "deg"},   {"C", "c"},
    {"ppm", "ppm"}, {"dBm", "dbm"}, {"H", "h"},     {"F", "f"},     {"S", "siemens"},
};

auto isSnake(const std::string& name) -> bool {
    if (name.empty() || name[0] < 'a' || name[0] > 'z') {
        return false;
    }
    for (const char c : name) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

auto lastName(const std::string& path) -> std::string {
    std::string name = path.substr(path.rfind('.') == std::string::npos ? 0 : path.rfind('.') + 1);
    while (name.size() >= 2 && name.compare(name.size() - 2, 2, "[]") == 0) {
        name.resize(name.size() - 2);
    }
    return name;
}

auto endsWithSuffix(const std::string& name, const std::string& suffix) -> bool {
    if (name == suffix) {
        return true;
    }
    const std::string tail = "_" + suffix;
    return name.size() > tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0;
}

}  // namespace

auto unitSuffix(std::string_view unit) -> const char* {
    for (const auto& u : kUnits) {
        if (unit == u.unit) {
            return u.suffix;
        }
    }
    return nullptr;
}

auto lintNames(const ToolSpec& spec) -> std::vector<std::string> {
    std::vector<std::string> problems;
    for (const auto& o : spec.options()) {
        if (!isSnake(o.name())) {
            problems.push_back("option '" + o.name() + "': the name is not snake_case");
        }
    }
    for (const auto& a : spec.actions()) {
        if (!isSnake(a.name())) {
            problems.push_back("action '" + a.name() + "': the name is not snake_case");
        }
        for (const auto& arg : a.args()) {
            if (!isSnake(arg.name)) {
                problems.push_back("argument '" + arg.name + "' of action '" + a.name() + "': the name is not snake_case");
            }
        }
    }
    for (const auto& f : spec.resultFields()) {
        if (f.unit.empty()) {
            continue;
        }
        const char* suffix = unitSuffix(f.unit);
        const std::string name = lastName(f.path);
        if (suffix == nullptr) {
            problems.push_back("field '" + f.path + "': no name suffix for the unit '" + f.unit + "' (add it to lint.cpp)");
        } else if (!endsWithSuffix(name, suffix)) {
            problems.push_back("field '" + f.path + "': the unit is " + f.unit + ", the name must end with '_" + suffix + "' (or be '" + suffix + "')");
        }
    }
    return problems;
}

auto checkExamples(const ToolSpec& spec) -> std::vector<std::string> {
    std::vector<std::string> problems;
    for (const auto& e : spec.examples()) {
        std::vector<std::string> words{spec.name()};
        std::istringstream in(e.args);
        for (std::string w; in >> w;) {
            words.push_back(w);
        }
        std::vector<char*> argv;
        for (auto& w : words) {
            argv.push_back(w.data());
        }
        argv.push_back(nullptr);
        try {
            parse(spec, static_cast<int>(words.size()), argv.data());
        } catch (const CliError& err) {
            problems.push_back("example '" + e.args + "': " + err.error().message);
        }
    }
    return problems;
}

}  // namespace rp::cli
