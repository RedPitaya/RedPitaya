/**
 * @brief The fields of the JSON result.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/result.h"

#include "rp-cli/error.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <set>
#include <stdexcept>

namespace rp::cli {

namespace {

struct Segment {
    std::string name;
    bool array;
};

auto segments(const std::string& path) -> std::vector<Segment> {
    std::vector<Segment> parts;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t dot = path.find('.', start);
        std::string part = path.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
        bool array = false;
        if (part.size() >= 2 && part.compare(part.size() - 2, 2, "[]") == 0) {
            array = true;
            part.resize(part.size() - 2);
        }
        parts.push_back({part, array});
        if (dot == std::string::npos) {
            break;
        }
        start = dot + 1;
    }
    return parts;
}

auto validName(const std::string& name) -> bool {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::islower(c) || std::isdigit(c) || c == '_'; });
}

// Every leaf of the result with its path in the declaration form ("a.b[].c"). A declared field of
// type any is a leaf whatever it holds: an object or an array in it is its value, not more fields.
auto leaves(const Json& value, const std::string& path, const std::set<std::string>& anyPaths, std::vector<std::pair<std::string, const Json*>>& out) -> void {
    if (!path.empty() && anyPaths.count(path) > 0) {
        out.emplace_back(path, &value);
    } else if (value.isObject()) {
        for (const auto& [key, item] : value.asObject()) {
            leaves(item, path.empty() ? key : path + "." + key, anyPaths, out);
        }
    } else if (value.isArray()) {
        for (const auto& item : value.asArray()) {
            leaves(item, path + "[]", anyPaths, out);
        }
    } else {
        out.emplace_back(path, &value);
    }
}

// The values at a declared path, through every element of its arrays; missing: a part is absent.
auto resolve(const Json& node, const std::vector<Segment>& parts, size_t i, std::vector<const Json*>& found, bool& missing) -> void {
    if (i == parts.size()) {
        found.push_back(&node);
        return;
    }
    const Json* child = node.isObject() ? node.find(parts[i].name) : nullptr;
    if (child == nullptr) {
        missing = true;
        return;
    }
    if (!parts[i].array) {
        resolve(*child, parts, i + 1, found, missing);
        return;
    }
    if (!child->isArray()) {
        missing = true;
        return;
    }
    for (const auto& item : child->asArray()) {
        resolve(item, parts, i + 1, found, missing);
    }
}

}  // namespace

auto fieldTypeName(FieldType type) -> const char* {
    switch (type) {
        case FieldType::Bool:
            return "bool";
        case FieldType::Int:
            return "int";
        case FieldType::UInt:
            return "uint";
        case FieldType::Float:
            return "float";
        case FieldType::String:
            return "string";
        case FieldType::Any:
            return "any";
    }
    return "any";
}

auto validFieldPath(const std::string& path) -> bool {
    if (path.empty() || path.front() == '.' || path.back() == '.') {
        return false;
    }
    for (const auto& s : segments(path)) {
        if (!validName(s.name)) {
            return false;
        }
    }
    return true;
}

auto fieldValueFits(const ResultField& field, const Json& value) -> bool {
    if (value.isNull()) {
        return field.nullable || field.type == FieldType::Any;
    }
    switch (field.type) {
        case FieldType::Bool:
            return value.isBool();
        case FieldType::Int:
            return value.type() == Json::Type::Int || (value.type() == Json::Type::UInt && value.asUInt() <= static_cast<uint64_t>(INT64_MAX));
        case FieldType::UInt:
            return value.type() == Json::Type::UInt || (value.type() == Json::Type::Int && value.asInt() >= 0);
        case FieldType::Float:
            return value.isNumber();
        case FieldType::String:
            return value.isString();
        case FieldType::Any:
            return true;
    }
    return false;
}

auto setAtPath(Json& root, const ResultField& field, const std::vector<size_t>& indices, Json value) -> void {
    const auto parts = segments(field.path);
    const size_t arrays = static_cast<size_t>(std::count_if(parts.begin(), parts.end(), [](const Segment& s) { return s.array; }));
    if (arrays != indices.size()) {
        throw std::logic_error("result field '" + field.path + "' needs " + std::to_string(arrays) + " index(es), got " + std::to_string(indices.size()));
    }
    auto index = indices.begin();
    Json* node = &root;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!node->isNull() && !node->isObject()) {
            throw std::logic_error("result field '" + field.path + "': '" + parts[i].name + "' is inside a value that is not an object");
        }
        node = &(*node)[parts[i].name];
        if (parts[i].array) {
            if (node->isNull()) {
                *node = Json::array();
            }
            if (!node->isArray()) {
                throw std::logic_error("result field '" + field.path + "': '" + parts[i].name + "' is not an array");
            }
            while (node->size() <= *index) {
                node->pushBack(Json());  // the elements before the index stay null until they are set
            }
            node = &node->element(*index++);
        }
    }
    *node = std::move(value);
}

auto setAtPath(Json& root, const ResultField& field, std::initializer_list<size_t> indices, Json value) -> void {
    setAtPath(root, field, std::vector<size_t>(indices), std::move(value));
}

auto setField(Json& root, const ResultField& field, std::initializer_list<size_t> indices, Json value) -> void {
    setField(root, field, std::vector<size_t>(indices), std::move(value));
}

auto setField(Json& root, const ResultField& field, const std::vector<size_t>& indices, Json value) -> void {
    if (!fieldValueFits(field, value) && strictResults()) {
        Json details = Json::object();
        details["field"] = field.path;
        details["type"] = fieldTypeName(field.type);
        details["nullable"] = field.nullable;
        details["value"] = value;
        throw CliError(Error{Exit::Internal, "Result field '" + field.path + "' gets a value of the wrong type", {}, std::move(details)});
    }
    try {
        setAtPath(root, field, indices, std::move(value));
    } catch (const std::logic_error& e) {
        throw CliError(Error{Exit::Internal, e.what(), {}, Json::object()});
    }
}

auto checkResult(const std::vector<ResultField>& fields, const std::string& action, const Json& result) -> std::vector<std::string> {
    std::vector<std::string> problems;
    std::vector<const ResultField*> applicable;
    for (const auto& f : fields) {
        if (f.action.empty() || f.action == action) {
            applicable.push_back(&f);
        }
    }
    // values that are not declared
    std::set<std::string> anyPaths;
    for (const ResultField* f : applicable) {
        if (f->type == FieldType::Any) {
            anyPaths.insert(f->path);
        }
    }
    std::vector<std::pair<std::string, const Json*>> found;
    leaves(result, "", anyPaths, found);
    std::set<std::string> reported;
    for (const auto& [path, value] : found) {
        const auto it = std::find_if(applicable.begin(), applicable.end(), [&](const ResultField* f) { return f->path == path; });
        if (it == applicable.end()) {
            if (reported.insert(path).second) {
                problems.push_back("'" + path + "' is not a declared result field");
            }
        }
    }
    // declared fields: present, of their type
    for (const ResultField* f : applicable) {
        std::vector<const Json*> values;
        bool missing = false;
        resolve(result, segments(f->path), 0, values, missing);
        if (missing) {
            problems.push_back("'" + f->path + "' is missing");
        }
        for (const Json* v : values) {
            if (!fieldValueFits(*f, *v)) {
                problems.push_back("'" + f->path + "' is " + (v->isNull() ? "null" : toString(*v)) + ", not a " + (f->nullable ? "" : "non-null ") + fieldTypeName(f->type));
                break;
            }
        }
    }
    return problems;
}

auto strictResults() -> bool {
    const char* env = std::getenv("RP_CLI_STRICT");
    return env != nullptr && std::strcmp(env, "1") == 0;
}

}  // namespace rp::cli
