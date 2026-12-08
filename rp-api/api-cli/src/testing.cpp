/**
 * @brief Helpers to run a tool body inside a unit test.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/testing.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace rp::cli::testing {

namespace {

struct FileCloser {
    auto operator()(std::FILE* file) const -> void {
        if (file != nullptr) {
            std::fclose(file);
        }
    }
};
using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

auto readAll(std::FILE* file) -> std::string {
    std::fflush(file);
    std::rewind(file);
    std::string text;
    char buffer[4096];
    size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        text.append(buffer, n);
    }
    return text;
}

#ifndef _WIN32
// Points fd 1 and 2 to the given files for its lifetime and restores them afterwards, also when the
// body throws.
class FdRedirect {
   public:
    FdRedirect(std::FILE* out, std::FILE* err) {
        flushAll();
        m_savedOut = ::dup(1);
        m_savedErr = ::dup(2);
        if (m_savedOut < 0 || m_savedErr < 0 || ::dup2(::fileno(out), 1) < 0 || ::dup2(::fileno(err), 2) < 0) {
            restore();
            throw std::runtime_error("runInProcess: cannot redirect stdout/stderr");
        }
    }
    ~FdRedirect() { restore(); }
    FdRedirect(const FdRedirect&) = delete;
    auto operator=(const FdRedirect&) -> FdRedirect& = delete;

   private:
    static auto flushAll() -> void {
        std::cout.flush();
        std::cerr.flush();
        std::fflush(stdout);
        std::fflush(stderr);
    }
    auto restore() -> void {
        flushAll();
        if (m_savedOut >= 0) {
            ::dup2(m_savedOut, 1);
            ::close(m_savedOut);
            m_savedOut = -1;
        }
        if (m_savedErr >= 0) {
            ::dup2(m_savedErr, 2);
            ::close(m_savedErr);
            m_savedErr = -1;
        }
    }

    int m_savedOut = -1;
    int m_savedErr = -1;
};
#endif

}  // namespace

namespace {

using Runner = std::function<int(int argc, char** argv, std::FILE* out, std::FILE* err)>;

auto runCaptured(const std::string& tool, const std::vector<std::string>& args, const Runner& runner) -> RunResult {
    FilePtr out(std::tmpfile());
    FilePtr err(std::tmpfile());
    if (!out || !err) {
        throw std::runtime_error("runInProcess: tmpfile() failed");
    }

    // argv must be writable: run() compacts it in place.
    std::vector<std::string> storage;
    storage.reserve(args.size() + 1);
    storage.push_back(tool);
    storage.insert(storage.end(), args.begin(), args.end());
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (auto& s : storage) {
        argv.push_back(s.data());
    }
    argv.push_back(nullptr);

    // the unit tests of a tool check its results strictly unless the test chose otherwise
    const bool setStrict = std::getenv("RP_CLI_STRICT") == nullptr;
    if (setStrict) {
        ::setenv("RP_CLI_STRICT", "1", 1);
    }
    RunResult result;
    {
#ifndef _WIN32
        FdRedirect redirect(out.get(), err.get());
        result.exitCode = runner(static_cast<int>(storage.size()), argv.data(), stdout, stderr);
#else
        // no descriptor redirection: only what goes through Output is captured
        result.exitCode = runner(static_cast<int>(storage.size()), argv.data(), out.get(), err.get());
#endif
    }
    if (setStrict) {
        ::unsetenv("RP_CLI_STRICT");
    }
    result.out = readAll(out.get());
    result.err = readAll(err.get());
    return result;
}

}  // namespace

auto runInProcess(const std::string& tool, const std::vector<std::string>& args, const Body& body) -> RunResult {
    return runCaptured(tool, args, [&](int argc, char** argv, std::FILE* o, std::FILE* e) { return detail::runWithStreams(tool, argc, argv, body, o, e); });
}

auto runInProcess(const ToolSpec& spec, const std::vector<std::string>& args, const SpecBody& body) -> RunResult {
    return runCaptured(spec.name(), args, [&](int argc, char** argv, std::FILE* o, std::FILE* e) { return detail::runSpecWithStreams(spec, argc, argv, body, o, e); });
}

namespace {

class DescribeChecker {
   public:
    auto run(const Json& d) -> std::vector<std::string> {
        object(d, "", {"schema", "tool", "version", "revision", "summary", "description", "model", "actions", "options", "result_fields", "exit_codes", "examples"});
        if (!d.isObject()) {
            return m_problems;
        }
        if (const Json* s = d.find("schema"); s == nullptr || !s->isString() || s->asString() != "rp-cli-describe/1") {
            problem("schema", "is not rp-cli-describe/1");
        }
        string(d, "tool", false, true);
        string(d, "version", false, false);
        string(d, "revision", false, false);
        string(d, "summary", false, true);
        string(d, "description", true, false);
        if (const Json* m = d.find("model"); m != nullptr && !m->isNull() && !m->isObject()) {
            problem("model", "is neither null nor an object");
        }
        each(d, "actions", [&](const Json& a, const std::string& p) {
            object(a, p, {"name", "forms", "kind", "default", "help", "args", "options", "deprecated"});
            name(a, p + ".name");
            forms(a, p);
            oneOf(a, p, "kind", {"read", "configure", "destructive"});
            boolean(a, p, "default");
            string(a, "help", false, true, p);
            each(
                a,
                "args",
                [&](const Json& x, const std::string& q) {
                    object(x, q, {"name", "type", "required", "variadic", "minimum", "maximum", "enum", "help"});
                    oneOf(x, q, "type", kTypes);
                    boolean(x, q, "required");
                    boolean(x, q, "variadic");
                    numberOrNull(x, q, "minimum");
                    numberOrNull(x, q, "maximum");
                },
                p);
            deprecation(a, p);
        });
        each(d, "options", [&](const Json& o, const std::string& p) {
            object(o,
                   p,
                   {"name",
                    "forms",
                    "type",
                    "unit",
                    "minimum",
                    "maximum",
                    "enum",
                    "default",
                    "required",
                    "repeatable",
                    "positional",
                    "attached_value",
                    "kind",
                    "group",
                    "standard",
                    "help",
                    "deprecated",
                    "requires",
                    "conflicts",
                    "infinite"});
            name(o, p + ".name");
            forms(o, p);
            oneOf(o, p, "type", kTypes);
            string(o, "unit", true, false, p);
            numberOrNull(o, p, "minimum");
            numberOrNull(o, p, "maximum");
            for (const char* key : {"required", "repeatable", "attached_value", "standard"}) {
                boolean(o, p, key);
            }
            oneOf(o, p, "kind", {"read", "configure", "destructive"});
            string(o, "help", false, true, p);
            if (const Json* def = o.find("default"); def != nullptr && (def->isArray() || def->isObject())) {
                problem(p + ".default", "is not a scalar");
            }
            deprecation(o, p);
        });
        each(d, "result_fields", [&](const Json& f, const std::string& p) {
            object(f, p, {"path", "type", "unit", "nullable", "action", "help"});
            string(f, "path", false, true, p);
            oneOf(f, p, "type", {"bool", "int", "uint", "float", "string", "any"});
            boolean(f, p, "nullable");
            string(f, "help", false, true, p);
        });
        each(d, "exit_codes", [&](const Json& c, const std::string& p) {
            object(c, p, {"code", "name", "remedy"});
            if (const Json* code = c.find("code"); code == nullptr || !(code->type() == Json::Type::Int || code->type() == Json::Type::UInt)) {
                problem(p + ".code", "is not an integer");
            }
            string(c, "name", false, true, p);
        });
        each(d, "examples", [&](const Json& e, const std::string& p) {
            object(e, p, {"args", "help", "runnable_on_mock"});
            string(e, "help", false, true, p);
            boolean(e, p, "runnable_on_mock");
        });
        return m_problems;
    }

   private:
    inline static const std::vector<std::string> kTypes = {"flag", "bool", "int", "uint", "float", "string", "enum", "path", "duration", "size", "key_value"};

    auto problem(const std::string& path, const std::string& what) -> void { m_problems.push_back(path + ": " + what); }

    // exactly these keys
    auto object(const Json& j, const std::string& path, const std::vector<std::string>& keys) -> void {
        if (!j.isObject()) {
            problem(path.empty() ? "(root)" : path, "is not an object");
            return;
        }
        for (const auto& k : keys) {
            if (j.find(k) == nullptr) {
                problem(path.empty() ? k : path + "." + k, "is missing");
            }
        }
        for (const auto& [k, v] : j.asObject()) {
            if (std::find(keys.begin(), keys.end(), k) == keys.end()) {
                problem(path.empty() ? k : path + "." + k, "is not allowed");
            }
        }
    }

    auto string(const Json& j, const std::string& key, bool nullable, bool nonEmpty, const std::string& path = "") -> void {
        const Json* v = j.find(key);
        const std::string p = path.empty() ? key : path + "." + key;
        if (v == nullptr || (v->isNull() && nullable)) {
            return;
        }
        if (!v->isString()) {
            problem(p, "is not a string");
        } else if (nonEmpty && v->asString().empty()) {
            problem(p, "is empty");
        }
    }

    auto boolean(const Json& j, const std::string& path, const std::string& key) -> void {
        if (const Json* v = j.find(key); v != nullptr && !v->isBool()) {
            problem(path + "." + key, "is not a bool");
        }
    }

    auto numberOrNull(const Json& j, const std::string& path, const std::string& key) -> void {
        if (const Json* v = j.find(key); v != nullptr && !v->isNull() && !v->isNumber()) {
            problem(path + "." + key, "is neither a number nor null");
        }
    }

    auto oneOf(const Json& j, const std::string& path, const std::string& key, const std::vector<std::string>& allowed) -> void {
        const Json* v = j.find(key);
        if (v != nullptr && (!v->isString() || std::find(allowed.begin(), allowed.end(), v->asString()) == allowed.end())) {
            problem(path + "." + key, "is not one of the allowed words");
        }
    }

    auto name(const Json& j, const std::string& path) -> void {
        const Json* v = j.find("name");
        if (v == nullptr || !v->isString()) {
            return;
        }
        const std::string& n = v->asString();
        const bool ok = !n.empty() && std::all_of(n.begin(), n.end(), [](unsigned char c) { return std::islower(c) || std::isdigit(c) || c == '_' || c == '-'; });
        if (!ok) {
            problem(path, "is not a valid name");
        }
    }

    auto forms(const Json& j, const std::string& path) -> void {
        const Json* v = j.find("forms");
        if (v == nullptr) {
            return;
        }
        if (!v->isArray() || v->size() == 0) {
            problem(path + ".forms", "is not a non-empty array");
            return;
        }
        for (const auto& f : v->asArray()) {
            if (!f.isString() || f.asString().size() < 2 || f.asString()[0] != '-') {
                problem(path + ".forms", "has an entry that is not a form");
            }
        }
    }

    auto deprecation(const Json& j, const std::string& path) -> void {
        const Json* v = j.find("deprecated");
        if (v == nullptr || v->isNull()) {
            return;
        }
        object(*v, path + ".deprecated", {"since", "replacement", "note"});
    }

    auto each(const Json& j, const std::string& key, const std::function<void(const Json&, const std::string&)>& check, const std::string& path = "") -> void {
        const Json* v = j.find(key);
        const std::string p = path.empty() ? key : path + "." + key;
        if (v == nullptr) {
            return;
        }
        if (!v->isArray()) {
            problem(p, "is not an array");
            return;
        }
        for (size_t i = 0; i < v->size(); ++i) {
            check(v->at(i), p + "[" + std::to_string(i) + "]");
        }
    }

    std::vector<std::string> m_problems;
};

}  // namespace

auto splitArgs(const std::string& args) -> std::vector<std::string> {
    std::vector<std::string> words;
    std::string word;
    bool inWord = false;
    char quote = 0;
    for (const char c : args) {
        if (quote != 0) {
            if (c == quote) {
                quote = 0;
            } else {
                word += c;
            }
        } else if (c == '\'' || c == '"') {
            quote = c;
            inWord = true;
        } else if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            if (inWord) {
                words.push_back(word);
                word.clear();
                inWord = false;
            }
        } else {
            word += c;
            inWord = true;
        }
    }
    if (quote != 0) {
        throw std::invalid_argument("an unclosed quote in: " + args);
    }
    if (inWord) {
        words.push_back(word);
    }
    return words;
}

auto runExamples(const ToolSpec& spec, const SpecBody& body, std::vector<ExampleRun>* runs) -> std::vector<std::string> {
    std::vector<std::string> problems;
    const std::string head = "{\"schema\":\"rp-cli/1\",\"tool\":" + toString(Json(spec.name())) + ",\"ok\":true,";
    for (const auto& example : spec.examples()) {
        if (!example.runnableOnMock) {
            continue;
        }
        std::vector<std::string> args;
        try {
            args = splitArgs(example.args);
        } catch (const std::exception& e) {
            problems.push_back(example.args + ": " + e.what());
            continue;
        }
        if (std::find(args.begin(), args.end(), "--json") == args.end()) {
            args.emplace_back("--json");
        }
        const RunResult r = runInProcess(spec, args, body);
        const std::string where = example.args + ": ";
        if (r.exitCode != 0) {
            problems.push_back(where + "exit code " + std::to_string(r.exitCode) + ", stdout: " + r.out + "stderr: " + r.err);
        } else if (r.out.rfind(head, 0) != 0 || r.out.empty() || r.out.back() != '\n' || r.out.find('\n') != r.out.size() - 1) {
            problems.push_back(where + "not one rp-cli/1 envelope with \"ok\":true on stdout: " + r.out);
        }
        if (runs != nullptr) {
            runs->push_back({example.args, r});
        }
    }
    return problems;
}

auto checkDescribe(const Json& describe) -> std::vector<std::string> {
    return DescribeChecker().run(describe);
}

}  // namespace rp::cli::testing
