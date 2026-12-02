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

#include "rp-cli/error.h"
#include "rp-cli/result.h"

namespace rp::cli {

// Int, UInt, Float take SI prefixes ("1M", "500m", units.h); Duration is seconds ("500ms", "5"),
// Size a whole number with k = 1024 ("16k"), KeyValue "KEY=VALUE" (choices: the keys).
enum class Type { Flag, Bool, Int, UInt, Float, String, Enum, Path, Duration, Size, KeyValue };
// What an option or an action does to the board: only reads, changes the state, or is dangerous
// (EEPROM, firmware, /etc). An MCP server does not offer Destructive ones.
enum class Kind { Read, Configure, Destructive };

auto typeName(Type type) -> const char*;  // "flag", "bool", "int", ..., "duration", "size", "key_value"
auto kindName(Kind kind) -> const char*;  // "read", "configure", "destructive"

// An option or action that still works but should not be used any more. Using it adds a warning
// (stderr; "warnings" in JSON mode); --describe shows it.
struct Deprecation {
    std::string since;        // build or version, e.g. "3.06"
    std::string replacement;  // what to use instead, e.g. "--freq"
    std::string note;
};

// A command line of the tool with what it does; runnableOnMock: it works without a board.
struct Example {
    std::string args;
    std::string help;
    bool runnableOnMock = false;
};

struct Range {
    double min = 0;
    double max = 0;
};

// The board model the ranges and choices of the table are for (rp-cli-board fills it).
struct BoardModel {
    int id = -1;
    std::string name;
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
    auto range(std::optional<Range> range) -> OptionSpec&;          // nullopt: no range (model not known)
    auto choices(std::vector<std::string> choices) -> OptionSpec&;  // Enum; the keys of a KeyValue
    auto allowInfinite() -> OptionSpec&;                            // Duration: "inf" is a value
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
    auto deprecated(Deprecation info) -> OptionSpec&;
    auto requiresOption(std::string option) -> OptionSpec&;  // given only together with that option
    auto conflictsWith(std::string option) -> OptionSpec&;   // never together with that option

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
    auto deprecation() const -> const std::optional<Deprecation>& { return m_deprecation; }
    auto takesValue() const -> bool { return m_type != Type::Flag; }
    auto infiniteAllowed() const -> bool { return m_infinite; }
    auto requiredOptions() const -> const std::vector<std::string>& { return m_requires; }
    auto conflictingOptions() const -> const std::vector<std::string>& { return m_conflicts; }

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
    std::optional<Deprecation> m_deprecation;
    bool m_infinite = false;
    std::vector<std::string> m_requires;
    std::vector<std::string> m_conflicts;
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
    auto argRange(std::optional<Range> range) -> ActionSpec&;          // nullopt: no range
    auto option(std::string name) -> ActionSpec&;                      // an option allowed with this action
    auto noOptions() -> ActionSpec&;                                   // only the standard options (--json, ...)
    auto kind(Kind kind) -> ActionSpec&;
    auto help(std::string text) -> ActionSpec&;
    // The action when none is given. jsonOnly: the tool shows its help without an action in the text
    // mode (profiles); --help says "(default with --json)".
    auto isDefault(bool jsonOnly = false) -> ActionSpec&;
    auto deprecated(Deprecation info) -> ActionSpec&;

    auto name() const -> const std::string& { return m_name; }
    auto aliases() const -> const std::vector<std::string>& { return m_aliases; }
    auto args() const -> const std::vector<ArgSpec>& { return m_args; }
    // The options allowed with this action (and the standard ones). Not restricted: every option is.
    auto options() const -> const std::vector<std::string>& { return m_options; }
    auto restrictsOptions() const -> bool { return m_restricted; }
    auto kindOf() const -> Kind { return m_kind; }
    auto helpText() const -> const std::string& { return m_help; }
    auto defaultAction() const -> bool { return m_default; }
    auto defaultOnlyWithJson() const -> bool { return m_defaultJsonOnly; }
    auto deprecation() const -> const std::optional<Deprecation>& { return m_deprecation; }

   private:
    std::string m_name;
    std::vector<std::string> m_aliases;
    std::vector<ArgSpec> m_args;
    std::vector<std::string> m_options;
    bool m_restricted = false;
    Kind m_kind = Kind::Read;
    std::string m_help;
    bool m_default = false;
    bool m_defaultJsonOnly = false;
    std::optional<Deprecation> m_deprecation;
};

class ToolSpec {
   public:
    // The declaration of a result field in progress; converts to its handle.
    class FieldDecl {
       public:
        FieldDecl(ToolSpec& spec, size_t index) : m_spec(spec), m_index(index) {}
        auto unit(std::string unit) -> FieldDecl&;
        auto action(std::string action) -> FieldDecl&;  // returned only by this action
        auto nullable() -> FieldDecl&;                  // may be null (could not be read)
        operator FieldRef() const { return FieldRef(m_index); }
        auto ref() const -> FieldRef { return FieldRef(m_index); }

       private:
        ToolSpec& m_spec;
        size_t m_index;
    };

    ToolSpec(std::string name, std::string summary);

    auto description(std::string text) -> ToolSpec&;
    auto usageLine(std::string line) -> ToolSpec&;  // first line of --help after "Usage: "
    // Adds an option; the reference stays valid while the spec lives.
    auto option(std::string name) -> OptionSpec&;
    auto action(std::string name) -> ActionSpec&;
    // Declares a field of the JSON result:
    //   const FieldRef rate = spec.field("fast_adc.rate_hz", FieldType::UInt, "ADC sample rate").unit("Hz").action("print");
    // The tool writes it through the handle (Output::set, setField); --describe lists it.
    auto field(std::string path, FieldType type, std::string help) -> FieldDecl;
    auto example(Example example) -> ToolSpec&;
    // Codes the tool returns besides the ones of the library (0, 1, 2, 3, 9, 10, 130).
    auto exitCodes(std::vector<Exit> codes) -> ToolSpec&;
    // The ranges and choices of the table are for this board model: --help names it, --describe
    // fills "model".
    auto boardModel(BoardModel model) -> ToolSpec&;
    // The ranges depend on the board model, but it could not be read: the ranges of the model are
    // not checked (librp still checks them). --help says so, run() adds a warning.
    auto boardModelUnknown(std::string reason) -> ToolSpec&;
    // --help, --version, --describe, --json, --quiet, --verbose (long forms only; "-h" if the tool does not
    // use it). An option the tool has already declared under one of these names is kept: the tool
    // gives the name its own meaning, run() does not interpret it then.
    auto addStandardOptions() -> ToolSpec&;
    // --timeout TIME for a tool that waits (a trigger, the end of a burst): a Duration, "inf" for no
    // limit, `def` its default ("10s"). values.get<Duration>("timeout"), Deadline::after (wait.h).
    auto addTimeoutOption(std::string def) -> ToolSpec&;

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
    auto resultFields() const -> const std::vector<ResultField>& { return m_resultFields; }
    auto fieldAt(FieldRef ref) const -> const ResultField&;  // std::out_of_range for a foreign handle
    auto examples() const -> const std::vector<Example>& { return m_examples; }
    auto model() const -> const std::optional<BoardModel>& { return m_model; }
    auto modelProblem() const -> const std::string& { return m_modelProblem; }
    // The codes of the library and the tool's own ones, sorted.
    auto allExitCodes() const -> std::vector<Exit>;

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
    std::vector<ResultField> m_resultFields;
    friend class FieldDecl;
    std::vector<Example> m_examples;
    std::vector<Exit> m_exitCodes;
    std::optional<BoardModel> m_model;
    std::string m_modelProblem;
};

}  // namespace rp::cli

#endif  // RP_CLI_SPEC_H
