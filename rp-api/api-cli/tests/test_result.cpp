#include <gtest/gtest.h>

#include <cstdlib>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "rp-cli/result.h"
#include "rp-cli/testing.h"

using namespace rp::cli;
using rp::cli::testing::runInProcess;

namespace {

auto field(std::string path, FieldType type, bool nullable = false, std::string action = "") -> ResultField {
    ResultField f;
    f.path = std::move(path);
    f.type = type;
    f.help = "x";
    f.action = std::move(action);
    f.nullable = nullable;
    return f;
}

auto has(const std::vector<std::string>& problems, const std::string& part) -> bool {
    for (const auto& p : problems) {
        if (p.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

// Strict mode on or off for one test (the unit tests run without NDEBUG: strict by default).
class StrictEnv {
   public:
    explicit StrictEnv(const char* value) { ::setenv("RP_CLI_STRICT", value, 1); }
    ~StrictEnv() { ::unsetenv("RP_CLI_STRICT"); }
};

}  // namespace

TEST(Result, Paths) {
    for (const char* ok : {"a", "a.b", "a_1.b2", "a[]", "a[].b", "a.b[]", "a[].b[].c"}) {
        EXPECT_TRUE(validFieldPath(ok)) << ok;
    }
    for (const char* bad : {"", ".a", "a.", "a..b", "A", "a-b", "a[", "a[0]", "[]", "a.[]", "a b"}) {
        EXPECT_FALSE(validFieldPath(bad)) << bad;
    }
}

TEST(Result, ValueFits) {
    EXPECT_TRUE(fieldValueFits(field("x", FieldType::UInt), Json(5u)));
    EXPECT_TRUE(fieldValueFits(field("x", FieldType::UInt), Json(5)));  // a non-negative int
    EXPECT_FALSE(fieldValueFits(field("x", FieldType::UInt), Json(-1)));
    EXPECT_FALSE(fieldValueFits(field("x", FieldType::UInt), Json(1.5)));
    EXPECT_TRUE(fieldValueFits(field("x", FieldType::Float), Json(2)));  // any number
    EXPECT_FALSE(fieldValueFits(field("x", FieldType::String), Json(2)));
    EXPECT_FALSE(fieldValueFits(field("x", FieldType::Bool), Json()));
    EXPECT_TRUE(fieldValueFits(field("x", FieldType::Bool, true), Json()));
    EXPECT_TRUE(fieldValueFits(field("x", FieldType::Any), Json::object()));
}

TEST(Result, SetAtPath) {
    Json root = Json::object();
    setAtPath(root, field("board.name", FieldType::String), {}, "STEMlab");
    setAtPath(root, field("adc.gain[].lv", FieldType::Float), {1}, 1.0);
    setAtPath(root, field("adc.gain[].hv", FieldType::Float), {1}, 20.0);
    setAtPath(root, field("dac.fs[]", FieldType::Float), {0}, 1.0);
    setAtPath(root, field("m[].n[].v", FieldType::Int), {0, 2}, 7);
    EXPECT_EQ(toString(root), R"({"board":{"name":"STEMlab"},"adc":{"gain":[null,{"lv":1,"hv":20}]},"dac":{"fs":[1]},"m":[{"n":[null,null,{"v":7}]}]})");
    EXPECT_THROW(setAtPath(root, field("adc.gain[].lv", FieldType::Float), {}, 1.0), std::logic_error);  // no index
    EXPECT_THROW(setAtPath(root, field("board.name", FieldType::String), {0}, "x"), std::logic_error);   // an index too many
    EXPECT_THROW(setAtPath(root, field("board.name.x", FieldType::String), {}, "x"), std::logic_error);  // inside a string
}

TEST(Result, CheckBothWays) {
    const std::vector<ResultField> fields = {field("a", FieldType::UInt), field("list[].v", FieldType::Float, true), field("only_x", FieldType::Bool, false, "x")};
    Json r = Json::object();
    r["a"] = 1u;
    r["list"].pushBack(Json::object())["v"] = 1.5;
    r["list"].pushBack(Json::object())["v"] = nullptr;
    EXPECT_TRUE(checkResult(fields, "", r).empty());
    EXPECT_TRUE(has(checkResult(fields, "x", r), "'only_x' is missing"));
    r["extra"] = true;
    r["list"].element(1)["w"] = 1;
    const auto problems = checkResult(fields, "", r);
    EXPECT_TRUE(has(problems, "'extra' is not a declared result field"));
    EXPECT_TRUE(has(problems, "'list[].w' is not a declared result field"));
}

TEST(Result, CheckMissingNullAndType) {
    const std::vector<ResultField> fields = {field("a", FieldType::UInt), field("b", FieldType::String), field("list[].v", FieldType::Float)};
    Json r = Json::object();
    r["a"] = nullptr;
    r["list"].pushBack(Json::object())["v"] = 1.0;
    r["list"].pushBack(Json::object());  // the second element lacks v
    const auto problems = checkResult(fields, "", r);
    EXPECT_TRUE(has(problems, "'a' is null, not a non-null uint"));
    EXPECT_TRUE(has(problems, "'b' is missing"));
    EXPECT_TRUE(has(problems, "'list[].v' is missing"));
    Json empty = Json::object();
    empty["a"] = 1u;
    empty["b"] = "x";
    empty["list"] = Json::array();  // no elements: nothing to miss
    EXPECT_TRUE(checkResult(fields, "", empty).empty());
}

// Through run(spec)

namespace {

struct Tool {
    ToolSpec spec{"tool", "A tool"};
    FieldRef rate;
    FieldRef gainLv;
    FieldRef name;
    Tool()
        : rate(spec.field("adc.rate_hz", FieldType::UInt, "Rate").unit("Hz")),
          gainLv(spec.field("adc.gain[].lv", FieldType::Float, "LV divider").nullable()),
          name(spec.field("name", FieldType::String, "Name").action("info")) {
        spec.action("info").alias("-i").help("Info");
        spec.addStandardOptions();
    }
};

}  // namespace

TEST(ResultRun, SetBuildsTheResult) {
    Tool t;
    const auto r = runInProcess(t.spec, {"--json"}, [&](const Values&, Output& out) {
        out.set(t.rate, 125000000u);
        out.set(t.gainLv, {0}, 1.0);
        out.set(t.gainLv, {1}, Json());
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find(R"("result":{"adc":{"rate_hz":125000000,"gain":[{"lv":1},{"lv":null}]}})"), std::string::npos) << r.out;
}

TEST(ResultRun, StrictMismatchIsInternal) {
    Tool t;
    const auto r = runInProcess(t.spec, {"--json", "-i"}, [&](const Values&, Output& out) {
        out.set(t.rate, 1u);
        out.result()["undeclared"] = 1;  // written around the declarations
        return 0;                        // name of -i is missing
    });
    EXPECT_EQ(r.exitCode, 9);
    EXPECT_NE(r.out.find(R"("name":"E_INTERNAL")"), std::string::npos);
    EXPECT_NE(r.out.find(R"("action":"info")"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("'undeclared' is not a declared result field"), std::string::npos);
    EXPECT_NE(r.out.find("'name' is missing"), std::string::npos);
}

TEST(ResultRun, LenientMismatchIsWarnings) {
    const StrictEnv env("0");
    Tool t;
    const auto r = runInProcess(t.spec, {"--json"}, [&](const Values&, Output& out) {
        out.set(t.rate, 1u);
        out.result()["undeclared"] = 1;
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_NE(r.out.find(R"("ok":true)"), std::string::npos);
    EXPECT_NE(r.out.find("Result: 'undeclared' is not a declared result field"), std::string::npos) << r.out;
}

TEST(ResultRun, WrongTypeAtSet) {
    Tool t;
    const auto r = runInProcess(t.spec, {"--json"}, [&](const Values&, Output& out) {
        out.set(t.rate, "fast");  // a string into a uint field
        return 0;
    });
    EXPECT_EQ(r.exitCode, 9);
    EXPECT_NE(r.out.find(R"("message":"Result field 'adc.rate_hz' gets a value of the wrong type")"), std::string::npos) << r.out;
}

TEST(ResultRun, TextModeIsNotChecked) {
    Tool t;
    const auto r = runInProcess(t.spec, {}, [&](const Values&, Output& out) {
        std::fputs("text\n", out.text());
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_EQ(r.out, "text\n");
}

TEST(ResultRun, HelpAndVersionAreNotChecked) {
    Tool t;
    EXPECT_EQ(runInProcess(t.spec, {"--json", "--help"}, [](const Values&, Output&) { return 0; }).exitCode, 0);
    EXPECT_EQ(runInProcess(t.spec, {"--json", "--version"}, [](const Values&, Output&) { return 0; }).exitCode, 0);
}

TEST(Result, AnyFieldHoldsObjectsAndArrays) {
    // an object or an array in a field of type any is its value, not undeclared fields
    const std::vector<ResultField> fields = {field("value", FieldType::Any), field("list[]", FieldType::Any)};
    Json r = Json::object();
    r["value"]["x"] = 1;
    r["value"]["y"].pushBack(2);
    r["list"].pushBack(Json::object())["k"] = true;
    EXPECT_TRUE(checkResult(fields, "", r).empty());
    r["other"] = 1;  // still found next to it
    EXPECT_TRUE(has(checkResult(fields, "", r), "'other' is not a declared result field"));
}

namespace {

// A random set of fields: up to 3 levels of names, some of them arrays, unique leaves, no leaf that
// is also the parent of another one.
auto randomFields(std::mt19937& rng) -> std::vector<ResultField> {
    std::uniform_int_distribution<int> depth(1, 3);
    std::uniform_int_distribution<int> name(0, 3);
    std::bernoulli_distribution isArray(0.3);
    std::uniform_int_distribution<int> types(0, 4);
    std::vector<ResultField> fields;
    std::set<std::string> leaves;
    std::set<std::string> parents;
    for (int n = std::uniform_int_distribution<int>(1, 8)(rng); n > 0; --n) {
        std::string path;
        std::vector<std::string> prefixes;
        const int levels = depth(rng);
        for (int l = 0; l < levels; ++l) {
            path += (path.empty() ? "" : ".") + std::string("n") + std::to_string(name(rng)) + (isArray(rng) ? "[]" : "");
            prefixes.push_back(path);
        }
        prefixes.pop_back();
        // the bare name of a prefix must not be a leaf and the leaf must not be a prefix
        const auto bare = [](std::string p) {
            std::string out;
            for (char c : p) {
                if (c != '[' && c != ']') {
                    out += c;
                }
            }
            return out;
        };
        bool clash = leaves.count(bare(path)) > 0 || parents.count(bare(path)) > 0;
        for (const auto& p : prefixes) {
            clash = clash || leaves.count(bare(p)) > 0;
        }
        // the same name must be an array everywhere or nowhere
        for (const auto& f : fields) {
            const auto a = f.path;
            for (size_t i = 0; i < std::min(a.size(), path.size()); ++i) {
                if (a[i] != path[i]) {
                    clash = clash || ((a[i] == '[' || path[i] == '[') && bare(a.substr(0, i)) == bare(path.substr(0, i)));
                    break;
                }
            }
        }
        if (clash) {
            continue;
        }
        leaves.insert(bare(path));
        for (const auto& p : prefixes) {
            parents.insert(bare(p));
        }
        static const FieldType kTypes[] = {FieldType::Bool, FieldType::Int, FieldType::UInt, FieldType::Float, FieldType::String};
        fields.push_back(field(path, kTypes[types(rng)]));
    }
    return fields;
}

auto valueOf(FieldType t) -> Json {
    switch (t) {
        case FieldType::Bool:
            return true;
        case FieldType::Int:
            return -3;
        case FieldType::UInt:
            return 3u;
        case FieldType::Float:
            return 1.5;
        case FieldType::String:
            return "s";
        case FieldType::Any:
            return Json();
    }
    return Json();
}

auto arrayCount(const std::string& path) -> size_t {
    size_t n = 0;
    for (size_t pos = path.find("[]"); pos != std::string::npos; pos = path.find("[]", pos + 2)) {
        ++n;
    }
    return n;
}

// Every field at every index combination of 2 elements per array.
auto fillAll(const std::vector<ResultField>& fields) -> Json {
    Json root = Json::object();
    for (const auto& f : fields) {
        const size_t n = arrayCount(f.path);
        for (size_t combo = 0; combo < (size_t{1} << n); ++combo) {
            const size_t i0 = combo & 1;
            const size_t i1 = (combo >> 1) & 1;
            const size_t i2 = (combo >> 2) & 1;
            switch (n) {
                case 0:
                    setAtPath(root, f, {}, valueOf(f.type));
                    break;
                case 1:
                    setAtPath(root, f, {i0}, valueOf(f.type));
                    break;
                case 2:
                    setAtPath(root, f, {i0, i1}, valueOf(f.type));
                    break;
                default:
                    setAtPath(root, f, {i0, i1, i2}, valueOf(f.type));
            }
        }
    }
    return root;
}

}  // namespace

TEST(ResultProperty, FilledIsCleanBrokenIsCaught) {
    std::mt19937 rng(20261130);
    int checkedMissing = 0;
    for (int run = 0; run < 2000; ++run) {
        const auto fields = randomFields(rng);
        if (fields.empty()) {
            continue;
        }
        const Json full = fillAll(fields);
        const auto clean = checkResult(fields, "", full);
        ASSERT_TRUE(clean.empty()) << toString(full) << " -> " << clean.front();

        // an extra leaf next to the first top-level object is caught
        Json extra = full;
        extra["zz_extra"] = 1;
        ASSERT_TRUE(has(checkResult(fields, "", extra), "'zz_extra' is not a declared result field"));

        // without one field's values (a field set at no index) the result is caught as missing
        const ResultField& dropped = fields[run % fields.size()];
        std::vector<ResultField> others;
        for (const auto& f : fields) {
            if (&f != &dropped) {
                others.push_back(f);
            }
        }
        const Json partial = fillAll(others);
        const auto problems = checkResult(fields, "", partial);
        ASSERT_FALSE(problems.empty()) << dropped.path << " in " << toString(partial);
        ++checkedMissing;
    }
    EXPECT_GT(checkedMissing, 1000);
}
