/**
 * @brief --describe of every console tool for every board model, as golden files.
 *
 *   cli_describe_all --check DIR    compare with the files in DIR and the READMEs; exit 1 on a difference
 *   cli_describe_all --update DIR   write the files (and remove the ones of tools or models gone)
 *                                   and the READMEs of the tools
 *   cli_describe_all --print TOOL [MODEL]   one description on stdout (MODEL: STEM_125_14_v1_1)
 *
 * Runs on the build host with the real hw-profiles (rp_HPSetModelOverride per model), without a
 * board and without librp. Besides the descriptions it checks every table for every model:
 * validate() (a default out of the range of one model breaks the tool on that model only), the
 * naming rules and the examples (lint.h). A tool that calls applyModel gets one file per model
 * (DIR/<tool>/<STEM_...>.json); the others one file (DIR/<tool>.json), and their description must
 * not depend on the model. "version" and "revision" are left empty, so a new build does not change
 * the files. DIR/board_models.json keeps the facts of every model (rp-cli-board).
 *
 * A tool with a README directory in tools.cpp also gets its README.md checked or written there:
 * README.intro.md (by hand) followed by rp::cli::renderMarkdown of its description (the model
 * STEM_125_14_v1_1 for a tool with one file per model). The directories are relative to the root of
 * the repository: RP_GOLDEN_SOURCE_ROOT, set by CMakeLists.txt, or --root DIR after the mode.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/describe.h"
#include "rp-cli/help.h"
#include "rp-cli/lint.h"
#include "rp-cli/testing.h"
#include "tools.h"

namespace fs = std::filesystem;
namespace board = rp::cli::board;

namespace {

#ifndef RP_GOLDEN_SOURCE_ROOT
#define RP_GOLDEN_SOURCE_ROOT ""
#endif

// The model whose description goes into the README of a tool with one file per model.
const char* const kReadmeModel = "STEM_125_14_v1_1";

fs::path g_root = RP_GOLDEN_SOURCE_ROOT;

struct Result {
    std::map<std::string, std::string> files;    // relative path -> content
    std::map<std::string, std::string> readmes;  // path relative to the root -> content
    std::vector<std::string> problems;
};

auto normalized(rp::cli::Json d) -> rp::cli::Json {
    d["version"] = "";
    d["revision"] = "";
    return d;
}

auto text(const rp::cli::Json& describe) -> std::string {
    return rp::cli::toString(normalized(describe), rp::cli::JsonStyle::Pretty) + "\n";
}

auto text(const rp::cli::ToolSpec& spec) -> std::string {
    return text(rp::cli::describe(spec));
}

auto readFile(const fs::path& path) -> std::string;

// README.md of a tool: its intro (README.intro.md) and the reference part from the description.
auto readme(const golden::Tool& tool, const rp::cli::Json& describe, Result& r) -> void {
    if (tool.readmeDir.empty()) {
        return;
    }
    const fs::path intro = g_root / tool.readmeDir / "README.intro.md";
    if (!fs::is_regular_file(intro)) {
        r.problems.push_back(tool.name + ": " + intro.string() + " is missing: write the intro of its README (what the tool does, its particulars)");
        return;
    }
    r.readmes[tool.readmeDir + "/README.md"] = rp::cli::renderMarkdown(normalized(describe), readFile(intro));
}

// A tool without an rp-cli table: one description, checked by the structure of the format.
auto generateDescribed(const golden::Tool& tool, Result& r) -> void {
    rp::cli::Json d;
    try {
        d = tool.describe();
    } catch (const std::exception& e) {
        r.problems.push_back(tool.name + ": the description throws: " + e.what());
        return;
    }
    for (const auto& p : rp::cli::testing::checkDescribe(d)) {
        r.problems.push_back(tool.name + ": " + p);
    }
    r.files[tool.name + ".json"] = text(d);
    readme(tool, d, r);
}

// The facts of every model: a change of a profile in hw-profiles shows in the diff, also when no
// tool table changes with it. Checks that the override gives the model asked for.
auto models(Result& r) -> void {
    rp::cli::Json list = rp::cli::Json::array();
    for (const int id : board::modelIds()) {
        const auto ctx = board::Context::forModel(id);
        if (!ctx.available()) {
            r.problems.push_back("model " + board::modelEnumName(id) + ": " + ctx.problem()->message);
            continue;
        }
        if (ctx.facts().modelId != id) {
            r.problems.push_back("model " + board::modelEnumName(id) + ": the override gave model " + std::to_string(ctx.facts().modelId));
        }
        list.pushBack(board::factsJson(ctx.facts()));
    }
    r.files["board_models.json"] = rp::cli::toString(list, rp::cli::JsonStyle::Pretty) + "\n";
}

auto generate() -> Result {
    Result r;
    models(r);
    for (const auto& tool : golden::tools()) {
        if (tool.describe) {
            generateDescribed(tool, r);
            continue;
        }
        std::map<int, std::string> perModel;
        std::map<int, rp::cli::Json> describedPerModel;
        bool byModel = false;
        bool linted = false;
        for (const int id : board::modelIds()) {
            const std::string model = board::modelEnumName(id);
            const auto ctx = board::Context::forModel(id);
            if (!ctx.available()) {
                r.problems.push_back(tool.name + " " + model + ": " + ctx.problem()->message);
                continue;
            }
            rp::cli::ToolSpec spec("", "");
            try {
                spec = tool.make(ctx);
            } catch (const std::exception& e) {
                r.problems.push_back(tool.name + " " + model + ": the table throws: " + e.what());
                continue;
            }
            for (const auto& p : spec.validate()) {
                r.problems.push_back(tool.name + " " + model + ": " + p);
            }
            if (!linted) {
                for (const auto& p : rp::cli::lintNames(spec)) {
                    r.problems.push_back(tool.name + ": " + p);
                }
                for (const auto& p : rp::cli::checkExamples(spec)) {
                    r.problems.push_back(tool.name + ": " + p);
                }
                linted = true;
            }
            byModel = byModel || spec.model().has_value();
            describedPerModel[id] = rp::cli::describe(spec);
            perModel[id] = text(describedPerModel[id]);
        }
        if (perModel.empty()) {
            continue;
        }
        if (byModel) {
            bool readmeDone = false;
            for (const auto& [id, content] : perModel) {
                r.files[tool.name + "/" + board::modelEnumName(id) + ".json"] = content;
                if (board::modelEnumName(id) == kReadmeModel) {
                    readme(tool, describedPerModel[id], r);
                    readmeDone = true;
                }
            }
            if (!readmeDone && !tool.readmeDir.empty()) {
                r.problems.push_back(tool.name + ": no description of " + kReadmeModel + " for its README");
            }
            continue;
        }
        const std::string& first = perModel.begin()->second;
        for (const auto& [id, content] : perModel) {
            if (content != first) {
                r.problems.push_back(tool.name + ": the description differs for " + board::modelEnumName(id) +
                                     " but the table does not name its model (call applyModel)");
                break;
            }
        }
        r.files[tool.name + ".json"] = first;
        readme(tool, describedPerModel.begin()->second, r);
    }
    return r;
}

auto readFile(const fs::path& path) -> std::string {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

auto existing(const fs::path& dir) -> std::map<std::string, std::string> {
    std::map<std::string, std::string> files;
    if (!fs::is_directory(dir)) {
        return files;
    }
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        if (e.is_regular_file() && e.path().extension() == ".json") {
            files[fs::relative(e.path(), dir).generic_string()] = readFile(e.path());
        }
    }
    return files;
}

// "line N: - expected / + got" of the first different line.
auto firstDifference(const std::string& expected, const std::string& got) -> std::string {
    std::istringstream a(expected);
    std::istringstream b(got);
    std::string la;
    std::string lb;
    for (int line = 1;; ++line) {
        const bool ha = static_cast<bool>(std::getline(a, la));
        const bool hb = static_cast<bool>(std::getline(b, lb));
        if (!ha && !hb) {
            return "";
        }
        if (!ha || !hb || la != lb) {
            return "line " + std::to_string(line) + ":\n    - " + (ha ? la : "(end)") + "\n    + " + (hb ? lb : "(end)");
        }
    }
}

auto printProblems(const std::vector<std::string>& problems) -> void {
    for (const auto& p : problems) {
        std::fprintf(stderr, "problem: %s\n", p.c_str());
    }
}

auto check(const fs::path& dir) -> int {
    const Result r = generate();
    printProblems(r.problems);
    const auto have = existing(dir);
    int differences = 0;
    for (const auto& [path, content] : r.files) {
        const auto it = have.find(path);
        if (it == have.end()) {
            std::fprintf(stderr, "missing: %s\n", path.c_str());
            ++differences;
        } else if (it->second != content) {
            std::fprintf(stderr, "differs: %s, %s\n", path.c_str(), firstDifference(it->second, content).c_str());
            ++differences;
        }
    }
    for (const auto& [path, content] : have) {
        if (r.files.count(path) == 0) {
            std::fprintf(stderr, "not generated any more: %s\n", path.c_str());
            ++differences;
        }
    }
    int readmeDifferences = 0;
    for (const auto& [path, content] : r.readmes) {
        const fs::path file = g_root / path;
        if (!fs::is_regular_file(file)) {
            std::fprintf(stderr, "missing: %s\n", path.c_str());
            ++readmeDifferences;
        } else if (const std::string have = readFile(file); have != content) {
            std::fprintf(stderr, "differs: %s, %s\n", path.c_str(), firstDifference(have, content).c_str());
            ++readmeDifferences;
        }
    }
    std::printf("%zu files, %zu READMEs, %d differences, %zu problems\n", r.files.size(), r.readmes.size(), differences + readmeDifferences, r.problems.size());
    if (differences != 0) {
        std::fprintf(stderr, "An interface changed. If that is intended: cli_describe_all --update %s, and commit the files.\n", dir.string().c_str());
    }
    if (readmeDifferences != 0) {
        std::fprintf(stderr,
                     "A README.md of a tool is generated: write the intro in README.intro.md next to it and the rest in the option table, "
                     "then cli_describe_all --update %s (cmake --build <dir> -t golden_update), and commit README.md with them.\n",
                     dir.string().c_str());
    }
    return differences == 0 && readmeDifferences == 0 && r.problems.empty() ? 0 : 1;
}

auto update(const fs::path& dir) -> int {
    const Result r = generate();
    if (!r.problems.empty()) {
        printProblems(r.problems);
        std::fprintf(stderr, "Nothing written: fix the problems first.\n");
        return 1;
    }
    int written = 0;
    for (const auto& [path, content] : existing(dir)) {
        if (r.files.count(path) == 0) {
            fs::remove(dir / path);
            std::printf("removed: %s\n", path.c_str());
        }
    }
    for (const auto& [path, content] : r.files) {
        const fs::path target = dir / path;
        fs::create_directories(target.parent_path());
        if (fs::exists(target) && readFile(target) == content) {
            continue;
        }
        std::ofstream(target, std::ios::binary) << content;
        std::printf("written: %s\n", path.c_str());
        ++written;
    }
    for (const auto& [path, content] : r.readmes) {
        const fs::path target = g_root / path;
        if (fs::exists(target) && readFile(target) == content) {
            continue;
        }
        std::ofstream(target, std::ios::binary) << content;
        std::printf("written: %s\n", path.c_str());
        ++written;
    }
    std::printf("%zu files, %zu READMEs, %d written\n", r.files.size(), r.readmes.size(), written);
    return 0;
}

auto print(const std::string& name, const std::string& model) -> int {
    for (const auto& tool : golden::tools()) {
        if (tool.name != name) {
            continue;
        }
        if (tool.describe) {
            std::fputs(text(tool.describe()).c_str(), stdout);
            return 0;
        }
        int id = board::modelIds().front();
        if (!model.empty()) {
            id = -1;
            for (const int m : board::modelIds()) {
                id = board::modelEnumName(m) == model ? m : id;
            }
        }
        const auto ctx = board::Context::forModel(id);
        if (!ctx.available()) {
            std::fprintf(stderr, "%s\n", ctx.problem()->message.c_str());
            return 2;
        }
        std::fputs(text(tool.make(ctx)).c_str(), stdout);
        return 0;
    }
    std::fprintf(stderr, "Unknown tool '%s'\n", name.c_str());
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.size() >= 4 && args[2] == "--root") {
        g_root = args[3];
        args.erase(args.begin() + 2, args.begin() + 4);
    }
    if (args.size() == 2 && args[0] == "--check") {
        return check(args[1]);
    }
    if (args.size() == 2 && args[0] == "--update") {
        return update(args[1]);
    }
    if ((args.size() == 2 || args.size() == 3) && args[0] == "--print") {
        return print(args[1], args.size() == 3 ? args[2] : "");
    }
    std::fputs("usage: cli_describe_all --check DIR [--root DIR] | --update DIR [--root DIR] | --print TOOL [MODEL]\n", stderr);
    return 2;
}
