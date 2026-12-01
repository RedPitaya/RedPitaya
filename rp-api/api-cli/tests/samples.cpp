/**
 * Prints sample documents of rp-cli, one JSON per line, for the full schema check
 * (schema/validate.py with jsonschema):
 *
 *   rp_cli_samples describe   --describe of several tables
 *   rp_cli_samples envelopes  the --json envelopes of every kind: results, warnings, every error
 *                             the library itself produces, --help/--version in JSON mode, a signal
 */

#include <csignal>
#include <cstdio>
#include <string>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

#include "rp-cli/describe.h"
#include "rp-cli/testing.h"

using namespace rp::cli;

namespace {

auto minimalSpec() -> ToolSpec {
    ToolSpec s("minimal", "Only the standard options");
    s.addStandardOptions();
    return s;
}

auto fullSpec() -> ToolSpec {
    ToolSpec s("full", "Every kind of option and action");
    s.description("A table that uses every feature of the option table.");
    s.option("size").shortName('s').type(Type::UInt).unit("samples").range({1, 16384}).def(uint64_t{1024}).positional(0).help("Samples");
    s.option("level").shortName('l').type(Type::Float).unit("V").range({-1, 1}).def(0.0).help("Level");
    s.option("offset").type(Type::Int).range({-100, 100}).help("Offset");
    s.option("mode").type(Type::Enum).choices({"fast", "slow"}).def(std::string("fast")).group("Mode").help("Mode");
    s.option("dc").shortName('e').type(Type::Bool).attachedValue().help("DC");
    s.option("file").type(Type::Path).kind(Kind::Configure).help("File");
    s.option("tag").type(Type::String).repeatable().help("Tags");
    s.option("old").alias("-old").deprecated({"3.06", "--mode", "kept for the old scripts"}).help("Old flag");
    s.option("secret").hidden().help("Hidden");
    s.action("print").alias("-p").alias("--print").help("Print").isDefault();
    s.action("value").alias("-v").arg("key", Type::Enum, "Key").argChoices({"a", "b"}).option("mode").help("Value");
    s.action("write")
        .alias("-w")
        .arg("key", Type::String, "Key")
        .arg("value", Type::Int, "Value")
        .argRange({0, 10})
        .optionalArg("note", Type::String, "Note")
        .kind(Kind::Destructive)
        .help("Write");
    s.action("legacy").alias("-L").deprecated({"", "-p", ""}).help("Old print");
    s.field("size", FieldType::UInt, "Samples taken").unit("samples");
    s.field("nested.list[]", FieldType::Float, "A list of numbers");
    s.field("value", FieldType::Any, "The value").action("value").nullable();
    s.example({"--json 100", "100 samples as JSON", true});
    s.exitCodes({Exit::Timeout, Exit::Hw});
    s.addStandardOptions();
    return s;
}

auto print(const std::string& line) -> void {
    std::fputs(line.c_str(), stdout);
    if (line.empty() || line.back() != '\n') {
        std::fputc('\n', stdout);
    }
}

auto envelopeOf(const ToolSpec& spec, const std::vector<std::string>& args, const SpecBody& body) -> void {
    print(testing::runInProcess(spec, args, body).out);
}

// The envelope a signal leaves: from a child process ended by SIGTERM.
auto interruptedEnvelope() -> std::string {
    int fds[2];
    if (pipe(fds) != 0) {
        return "";
    }
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[1], 1);
        close(fds[0]);
        ToolSpec spec("sig", "Signal");
        spec.addStandardOptions();
        std::string a0 = "sig";
        std::string a1 = "--json";
        char* argv[] = {a0.data(), a1.data(), nullptr};
        _exit(run(spec, 2, argv, [](const Values&, Output&) {
            std::raise(SIGTERM);
            return 0;
        }));
    }
    close(fds[1]);
    std::string out;
    char buf[512];
    ssize_t n = 0;
    while ((n = read(fds[0], buf, sizeof(buf))) > 0) {
        out.append(buf, static_cast<size_t>(n));
    }
    close(fds[0]);
    waitpid(pid, nullptr, 0);
    return out;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "";
    if (what == "describe") {
        print(toString(describe(minimalSpec())));
        print(toString(describe(fullSpec())));
        // the ranges of a board model (rp-cli-board fills it from the board)
        auto withModel = fullSpec();
        withModel.boardModel(BoardModel{2, "STEMlab 125-14 v1.1"});
        print(toString(describe(withModel)));
        auto unknownModel = fullSpec();
        unknownModel.boardModelUnknown("rp_HPGetModel failed");
        print(toString(describe(unknownModel)));
        return 0;
    }
    if (what == "envelopes") {
        const ToolSpec full = fullSpec();
        const auto ok = [](const Values& v, Output& out) {
            out.result()["size"] = v.get<uint64_t>("size");
            out.result()["nested"]["list"].pushBack(1.5);
            return 0;
        };
        envelopeOf(full, {"--json", "100"}, ok);                                                                     // success
        envelopeOf(full, {"--json", "100", "--old"}, ok);                                                            // with a deprecation warning
        envelopeOf(full, {"--json", "--sise=1"}, ok);                                                                // E_PARAM with a suggestion
        envelopeOf(full, {"--json", "99999"}, ok);                                                                   // E_RANGE
        envelopeOf(full, {"--json", "-v", "c"}, ok);                                                                 // E_PARAM with choices
        envelopeOf(full, {"--json", "--help"}, ok);                                                                  // help as the result
        envelopeOf(full, {"--json", "--version"}, ok);                                                               // version as the result
        envelopeOf(full, {"--json", "1"}, [](const Values&, Output&) { return 4; });                                 // E_GENERIC
        envelopeOf(full, {"--json", "1"}, [](const Values&, Output&) -> int { throw std::runtime_error("boom"); });  // E_INTERNAL
        for (const Exit code : {Exit::Busy, Exit::Timeout, Exit::Hw, Exit::Unsupported, Exit::Incomplete}) {
            envelopeOf(full, {"--json", "1"}, [code](const Values&, Output&) -> int { fail(code, "A sample error"); });
        }
        ToolSpec broken("broken", "A wrong table");
        broken.option("a").shortName('x').help("A");
        broken.option("b").shortName('x').help("B");
        broken.addStandardOptions();
        envelopeOf(broken, {"--json"}, ok);  // E_INTERNAL with the problems
        print(interruptedEnvelope());        // E_INTERRUPTED
        return 0;
    }
    std::fputs("usage: rp_cli_samples describe|envelopes\n", stderr);
    return 2;
}
