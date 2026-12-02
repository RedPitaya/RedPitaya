/**
 * @brief --describe: the machine-readable description of a tool (rp-cli-describe/1).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/describe.h"

#include "rp-cli/parse.h"

#include "rp-cli/version.h"

namespace rp::cli {

namespace {

auto orNull(const std::string& text) -> Json {
    return text.empty() ? Json() : Json(text);
}

auto list(const std::vector<std::string>& items) -> Json {
    Json a = Json::array();
    for (const auto& i : items) {
        a.pushBack(i);
    }
    return a;
}

auto deprecationJson(const std::optional<Deprecation>& d) -> Json {
    if (!d) {
        return Json();
    }
    Json j = Json::object();
    j["since"] = orNull(d->since);
    j["replacement"] = orNull(d->replacement);
    j["note"] = orNull(d->note);
    return j;
}

auto rangeMin(const std::optional<Range>& r) -> Json {
    return r ? Json(r->min) : Json();
}

auto rangeMax(const std::optional<Range>& r) -> Json {
    return r ? Json(r->max) : Json();
}

auto optionJson(const OptionSpec& o) -> Json {
    Json j = Json::object();
    j["name"] = o.name();
    Json forms = Json::array();
    if (o.shortLetter() != 0) {
        forms.pushBack(std::string("-") + o.shortLetter());
    }
    forms.pushBack("--" + o.name());
    for (const auto& a : o.aliases()) {
        forms.pushBack(a);
    }
    j["forms"] = std::move(forms);
    j["type"] = typeName(o.valueType());
    j["unit"] = o.valueType() == Type::Duration && o.unitName().empty() ? Json("s") : orNull(o.unitName());
    j["minimum"] = rangeMin(o.valueRange());
    j["maximum"] = rangeMax(o.valueRange());
    j["enum"] = o.choiceList().empty() ? Json() : list(o.choiceList());
    j["default"] = valueToJson(normalizedDefault(o));  // base units: a duration in seconds
    j["required"] = o.isRequired();
    j["repeatable"] = o.isRepeatable();
    j["positional"] = o.positionalIndex() ? Json(*o.positionalIndex()) : Json();
    j["attached_value"] = o.takesAttachedValue();
    j["kind"] = kindName(o.kindOf());
    j["group"] = orNull(o.groupName());
    j["standard"] = o.isStandard();
    j["help"] = o.helpText();
    j["deprecated"] = deprecationJson(o.deprecation());
    j["requires"] = list(o.requiredOptions());
    j["conflicts"] = list(o.conflictingOptions());
    j["infinite"] = o.infiniteAllowed();
    return j;
}

auto actionJson(const ActionSpec& a) -> Json {
    Json j = Json::object();
    j["name"] = a.name();
    j["forms"] = list(a.aliases());
    j["kind"] = kindName(a.kindOf());
    j["default"] = a.defaultAction();
    j["help"] = a.helpText();
    Json args = Json::array();
    for (const auto& arg : a.args()) {
        Json x = Json::object();
        x["name"] = arg.name;
        x["type"] = typeName(arg.type);
        x["required"] = arg.required;
        x["variadic"] = arg.variadic;
        x["minimum"] = rangeMin(arg.range);
        x["maximum"] = rangeMax(arg.range);
        x["enum"] = arg.choices.empty() ? Json() : list(arg.choices);
        x["help"] = arg.help;
        args.pushBack(std::move(x));
    }
    j["args"] = std::move(args);
    // null: every option applies; otherwise the names of the options allowed with this action
    j["options"] = a.restrictsOptions() ? list(a.options()) : Json();  // [] : only the standard options
    j["deprecated"] = deprecationJson(a.deprecation());
    return j;
}

}  // namespace

auto valueToJson(const Value& value) -> Json {
    if (const auto* b = std::get_if<bool>(&value)) {
        return *b;
    }
    if (const auto* i = std::get_if<int64_t>(&value)) {
        return *i;
    }
    if (const auto* u = std::get_if<uint64_t>(&value)) {
        return *u;
    }
    if (const auto* d = std::get_if<double>(&value)) {
        return *d;
    }
    if (const auto* s = std::get_if<std::string>(&value)) {
        return *s;
    }
    return Json();
}

auto describe(const ToolSpec& spec) -> Json {
    Json d = Json::object();
    d["schema"] = kDescribeSchema;
    d["tool"] = spec.name();
    d["version"] = buildVersion();
    d["revision"] = buildRevision();
    d["summary"] = spec.summary();
    d["description"] = orNull(spec.descriptionText());
    d["model"] = Json();  // the board model whose ranges are shown
    if (spec.model()) {
        d["model"] = Json::object();
        d["model"]["id"] = spec.model()->id;
        d["model"]["name"] = spec.model()->name;
    }
    Json actions = Json::array();
    for (const auto& a : spec.actions()) {
        actions.pushBack(actionJson(a));
    }
    d["actions"] = std::move(actions);
    Json options = Json::array();
    for (const auto& o : spec.options()) {
        if (!o.isHidden()) {
            options.pushBack(optionJson(o));
        }
    }
    d["options"] = std::move(options);
    Json fields = Json::array();
    for (const auto& f : spec.resultFields()) {
        Json x = Json::object();
        x["path"] = f.path;
        x["type"] = fieldTypeName(f.type);
        x["unit"] = orNull(f.unit);
        x["nullable"] = f.nullable;
        x["action"] = orNull(f.action);
        x["help"] = f.help;
        fields.pushBack(std::move(x));
    }
    d["result_fields"] = std::move(fields);
    Json codes = Json::array();
    for (const Exit c : spec.allExitCodes()) {
        Json x = Json::object();
        x["code"] = toInt(c);
        x["name"] = exitName(c);
        x["remedy"] = orNull(defaultRemedy(c));
        codes.pushBack(std::move(x));
    }
    d["exit_codes"] = std::move(codes);
    Json examples = Json::array();
    for (const auto& e : spec.examples()) {
        Json x = Json::object();
        x["args"] = e.args;
        x["help"] = e.help;
        x["runnable_on_mock"] = e.runnableOnMock;
        examples.pushBack(std::move(x));
    }
    d["examples"] = std::move(examples);
    return d;
}

}  // namespace rp::cli
