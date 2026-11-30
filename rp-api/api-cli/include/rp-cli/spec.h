/**
 * @brief The option table of a console tool: options, actions and the tool itself.
 *
 * One table per tool. Parsing (parse.h), --help and --version (help.h) and later --describe are
 * made from it, so the help can not drift from what the tool accepts.
 *
 *   ToolSpec spec("profiles", "Show the hardware profile of the board");
 *   spec.action("value").alias("-v").alias("--value").arg("key", Type::Enum, "Profile key").choices(...);
 *   spec.option("size").type(Type::UInt).unit("samples").range({1, 16384}).positional(0);
 *   spec.addStandardOptions();
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_SPEC_H
#define RP_CLI_SPEC_H

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace rp::cli {

enum class Type { Flag, Bool, Int, UInt, Float, String, Enum, Path };
// What an option or an action does to the board: only reads, changes the state, or is dangerous
// (EEPROM, firmware, /etc). An MCP server does not offer Destructive ones.
enum class Kind { Read, Configure, Destructive };

auto typeName(Type type) -> const char*;  // "flag", "bool", "int", ...
auto kindName(Kind kind) -> const char*;  // "read", "configure", "destructive"

struct Range {
    double min = 0;
    double max = 0;
};

// A parsed value: bool, signed or unsigned integer, double, or string (String, Enum, Path).
using Value = std::variant<std::monostate, bool, int64_t, uint64_t, double, std::string>;

auto valueToString(const Value& value) -> std::string;

class OptionSpec {
   public:
    explicit OptionSpec(std::string name);

    auto shortName(char letter) -> OptionSpec&;                     // "-x"
    auto type(Type type) -> OptionSpec&;                            // default Flag
    auto unit(std::string unit) -> OptionSpec&;                     // "Hz", "V", "s", "samples"
    auto range(Range range) -> OptionSpec&;                         // numeric types
    auto choices(std::vector<std::string> choices) -> OptionSpec&;  // Enum
    auto def(Value value) -> OptionSpec&;                           // default value
    auto required() -> OptionSpec&;
    auto repeatable() -> OptionSpec&;
    auto positional(int index) -> OptionSpec&;    // also taken as the index-th positional argument
    auto alias(std::string form) -> OptionSpec&;  // an exact old form: "-sdac", "-calib", "--tr_ch"
    auto attachedValue() -> OptionSpec&;          // the old "-a1.0" form (also "-a=1.0")
    auto kind(Kind kind) -> OptionSpec&;
    auto group(std::string group) -> OptionSpec&;  // section of --help
    auto help(std::string text) -> OptionSpec&;
    auto valueName(std::string name) -> OptionSpec&;  // shown in --help, default from the type
    auto hidden() -> OptionSpec&;
    auto standard() -> OptionSpec&;  // set by addStandardOptions()

    auto name() const -> const std::string& { return m_name; }
    auto shortLetter() const -> char { return m_short; }
    auto valueType() const -> Type { return m_type; }
    auto unitName() const -> const std::string& { return m_unit; }
    auto valueRange() const -> const std::optional<Range>& { return m_range; }
    auto choiceList() const -> const std::vector<std::string>& { return m_choices; }
    auto defaultValue() const -> const Value& { return m_default; }
    auto isRequired() const -> bool { return m_required; }
    auto isRepeatable() const -> bool { return m_repeatable; }
    auto positionalIndex() const -> std::optional<int> { return m_positional; }
    auto aliases() const -> const std::vector<std::string>& { return m_aliases; }
    auto takesAttachedValue() const -> bool { return m_attached; }
    auto kindOf() const -> Kind { return m_kind; }
    auto groupName() const -> const std::string& { return m_group; }
    auto helpText() const -> const std::string& { return m_help; }
    auto valueLabel() const -> std::string;
    auto isHidden() const -> bool { return m_hidden; }
    auto isStandard() const -> bool { return m_standard; }
    auto takesValue() const -> bool { return m_type != Type::Flag; }

   private:
    std::string m_name;
    char m_short = 0;
    Type m_type = Type::Flag;
    std::string m_unit;
    std::optional<Range> m_range;
    std::vector<std::string> m_choices;
    Value m_default;
    bool m_required = false;
    bool m_repeatable = false;
    std::optional<int> m_positional;
    std::vector<std::string> m_aliases;
    bool m_attached = false;
    Kind m_kind = Kind::Read;
    std::string m_group;
    std::string m_help;
    std::string m_valueName;
    bool m_hidden = false;
    bool m_standard = false;
};

// A positional argument of an action ("-v KEY": key).
struct ArgSpec {
    std::string name;
    Type type = Type::String;
    std::string help;
    bool required = true;
    bool variadic = false;  // takes the rest of the positional arguments
    std::vector<std::string> choices;
    std::optional<Range> range;
};

// A mode of the tool, exclusive with the other actions ("profiles -p", "-v KEY", "-w KEY VALUE").
class ActionSpec {
   public:
    explicit ActionSpec(std::string name);

    auto alias(std::string form) -> ActionSpec&;                             // "-v", "--value"
    auto arg(std::string name, Type type, std::string help) -> ActionSpec&;  // required
    auto optionalArg(std::string name, Type type, std::string help) -> ActionSpec&;
    auto variadicArg(std::string name, Type type, std::string help) -> ActionSpec&;
    auto argChoices(std::vector<std::string> choices) -> ActionSpec&;  // of the last arg
    auto argRange(Range range) -> ActionSpec&;                         // of the last arg
    auto option(std::string name) -> ActionSpec&;                      // an option allowed with this action
    auto kind(Kind kind) -> ActionSpec&;
    auto help(std::string text) -> ActionSpec&;
    auto isDefault() -> ActionSpec&;  // the action when none is given

    auto name() const -> const std::string& { return m_name; }
    auto aliases() const -> const std::vector<std::string>& { return m_aliases; }
    auto args() const -> const std::vector<ArgSpec>& { return m_args; }
    // Empty: every option is allowed with this action.
    auto options() const -> const std::vector<std::string>& { return m_options; }
    auto kindOf() const -> Kind { return m_kind; }
    auto helpText() const -> const std::string& { return m_help; }
    auto defaultAction() const -> bool { return m_default; }

   private:
    std::string m_name;
    std::vector<std::string> m_aliases;
    std::vector<ArgSpec> m_args;
    std::vector<std::string> m_options;
    Kind m_kind = Kind::Read;
    std::string m_help;
    bool m_default = false;
};

class ToolSpec {
   public:
    ToolSpec(std::string name, std::string summary);

    auto description(std::string text) -> ToolSpec&;
    auto usageLine(std::string line) -> ToolSpec&;  // first line of --help after "Usage: "
    // Adds an option; the reference stays valid while the spec lives.
    auto option(std::string name) -> OptionSpec&;
    auto action(std::string name) -> ActionSpec&;
    // --help, --version, --json, --quiet, --verbose (long forms only; "-h" if the tool does not
    // use it). An option the tool has already declared under one of these names is kept: the tool
    // gives the name its own meaning, run() does not interpret it then.
    auto addStandardOptions() -> ToolSpec&;

    auto name() const -> const std::string& { return m_name; }
    auto summary() const -> const std::string& { return m_summary; }
    auto descriptionText() const -> const std::string& { return m_description; }
    auto usage() const -> const std::string& { return m_usage; }
    auto options() const -> const std::deque<OptionSpec>& { return m_options; }
    auto actions() const -> const std::deque<ActionSpec>& { return m_actions; }
    auto findOption(const std::string& name) const -> const OptionSpec*;
    auto findAction(const std::string& name) const -> const ActionSpec*;
    // Is the standard option `name` (json, quiet, ...) the one of run(), not the tool's own?
    auto hasStandard(const std::string& name) const -> bool;

    // Self-check of the table: duplicate names and forms, defaults out of range, gaps in the
    // positional indices, missing help... Empty when the table is fine.
    auto validate() const -> std::vector<std::string>;

   private:
    std::string m_name;
    std::string m_summary;
    std::string m_description;
    std::string m_usage;
    std::deque<OptionSpec> m_options;
    std::deque<ActionSpec> m_actions;
};

}  // namespace rp::cli

#endif  // RP_CLI_SPEC_H
