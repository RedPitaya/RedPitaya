#include <gtest/gtest.h>

#include <csignal>
#include <cstdio>
#include <stdexcept>

#include <sys/wait.h>
#include <unistd.h>
#include <string>
#include <vector>

#include "rp-cli/testing.h"
#include "rp-cli/wait.h"
#include "rp-cli/version.h"

using rp::cli::Exit;
using rp::cli::fail;
using rp::cli::Output;
using rp::cli::testing::runInProcess;

namespace {

auto argsOf(int argc, char** argv) -> std::vector<std::string> {
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return args;
}

}  // namespace

TEST(Run, StandardFlagsAreRemoved) {
    std::vector<std::string> seen;
    bool json = false;
    const auto r = runInProcess("t", {"-p", "--json", "KEY", "--quiet", "--verbose"}, [&](int argc, char** argv, Output& out) {
        seen = argsOf(argc, argv);
        json = out.isJson();
        EXPECT_EQ(argv[argc], nullptr);
        EXPECT_EQ(out.verbosity(), rp::cli::Verbosity::Verbose);  // the last one wins
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(json);
    EXPECT_EQ(seen, (std::vector<std::string>{"-p", "KEY"}));
}

TEST(Run, FlagsAfterSeparatorAreKept) {
    std::vector<std::string> seen;
    runInProcess("t", {"--", "--json"}, [&](int argc, char** argv, Output& out) {
        seen = argsOf(argc, argv);
        EXPECT_FALSE(out.isJson());
        return 0;
    });
    EXPECT_EQ(seen, (std::vector<std::string>{"--", "--json"}));
}

TEST(Run, SuccessWithoutFinishPrintsEnvelope) {
    const auto r = runInProcess("t", {"--json"}, [](int, char**, Output& out) {
        out.result()["value"] = 14;
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_NE(r.out.find(R"("ok":true,"result":{"value":14})"), std::string::npos);
}

TEST(Run, CliErrorBecomesExitCodeAndEnvelope) {
    const auto r = runInProcess("t", {"--json"}, [](int, char**, Output&) -> int { fail(Exit::Timeout, "No trigger"); });
    EXPECT_EQ(r.exitCode, 5);
    EXPECT_NE(r.out.find(R"("name":"E_TIMEOUT")"), std::string::npos);
}

TEST(Run, CliErrorInTextModeGoesToStderr) {
    const auto r = runInProcess("t", {}, [](int, char**, Output&) -> int { fail(Exit::Param, "Bad"); });
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(r.err, "t: error: Bad\n");
}

TEST(Run, StdExceptionIsInternal) {
    const auto r = runInProcess("t", {"--json"}, [](int, char**, Output&) -> int { throw std::runtime_error("boom"); });
    EXPECT_EQ(r.exitCode, 9);
    EXPECT_NE(r.out.find(R"("name":"E_INTERNAL")"), std::string::npos);
    EXPECT_NE(r.out.find("boom"), std::string::npos);
}

TEST(Run, UnknownExceptionIsInternal) {
    const auto r = runInProcess("t", {}, [](int, char**, Output&) -> int { throw 42; });
    EXPECT_EQ(r.exitCode, 9);
}

TEST(Run, LegacyNonzeroCodeInTextModeIsKept) {
    const auto r = runInProcess("t", {}, [](int, char**, Output& out) {
        std::fputs("[Error]\n", out.text());
        return 4;
    });
    EXPECT_EQ(r.exitCode, 4);
    EXPECT_EQ(r.out, "[Error]\n");
    EXPECT_EQ(r.err, "");
}

TEST(Run, LegacyNonzeroCodeInJsonModeIsGeneric) {
    const auto r = runInProcess("t", {"--json"}, [](int, char**, Output&) { return 4; });
    EXPECT_EQ(r.exitCode, 1);
    EXPECT_NE(r.out.find(R"("name":"E_GENERIC")"), std::string::npos);
    EXPECT_NE(r.out.find(R"("details":{"exit_code":4})"), std::string::npos);
}

TEST(Run, BodyThatFinishedKeepsItsCode) {
    const auto r = runInProcess("t", {"--json"}, [](int, char**, Output& out) { return out.finishError(rp::cli::Error{Exit::Busy, "Busy", "", rp::cli::Json::object()}); });
    EXPECT_EQ(r.exitCode, 4);
    EXPECT_EQ(r.out.find('\n'), r.out.size() - 1);
}

TEST(Run, PrintfIsCaptured) {
    // old printing code of a tool (printf, puts) goes to fd 1 directly
    const auto r = runInProcess("t", {}, [](int, char**, Output&) {
        std::printf("legacy %d\n", 42);
        std::fprintf(stderr, "to stderr\n");
        return 0;
    });
    EXPECT_EQ(r.out, "legacy 42\n");
    EXPECT_EQ(r.err, "to stderr\n");
}

TEST(Run, Version) {
    EXPECT_GT(std::string(rp::cli::buildVersion()).size(), 0u);
    EXPECT_GT(std::string(rp::cli::buildRevision()).size(), 0u);
}

namespace {

struct ChildResult {
    bool exited = false;
    int code = -1;
    std::string out, err;
};

// Runs the body in a child process; stdout and stderr of the child are collected through pipes.
auto runInChild(const std::vector<std::string>& args, const rp::cli::Body& body, bool ignoreSigint = false) -> ChildResult {
    int outPipe[2];
    int errPipe[2];
    if (pipe(outPipe) != 0 || pipe(errPipe) != 0) {
        return {};
    }
    std::fflush(stdout);
    std::fflush(stderr);
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(outPipe[1], 1);
        dup2(errPipe[1], 2);
        close(outPipe[0]);
        close(errPipe[0]);
        if (ignoreSigint) {
            std::signal(SIGINT, SIG_IGN);
        }
        std::vector<std::string> storage{"sig"};
        storage.insert(storage.end(), args.begin(), args.end());
        std::vector<char*> argv;
        for (auto& a : storage) {
            argv.push_back(a.data());
        }
        argv.push_back(nullptr);
        _exit(rp::cli::run("sig", static_cast<int>(storage.size()), argv.data(), body));
    }
    close(outPipe[1]);
    close(errPipe[1]);
    auto drain = [](int fd) {
        std::string s;
        char buf[1024];
        ssize_t n = 0;
        while ((n = read(fd, buf, sizeof(buf))) > 0) {
            s.append(buf, static_cast<size_t>(n));
        }
        close(fd);
        return s;
    };
    ChildResult r;
    r.out = drain(outPipe[0]);
    r.err = drain(errPipe[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    r.exited = WIFEXITED(status);
    r.code = r.exited ? WEXITSTATUS(status) : -WTERMSIG(status);
    return r;
}

}  // namespace

TEST(RunSignals, SigintInJsonModeGivesInterruptedEnvelope) {
    const auto r = runInChild({"--json"}, [](int, char**, Output& out) {
        out.result()["partial"] = 1;
        std::raise(SIGINT);
        return 0;
    });
    EXPECT_TRUE(r.exited);  // the body returned; run() turned the first signal into E_INTERRUPTED
    EXPECT_EQ(r.code, 130);
    EXPECT_EQ(r.out.find('\n'), r.out.size() - 1) << r.out;
    EXPECT_EQ(r.out.rfind(R"({"schema":"rp-cli/1","tool":"sig","ok":false,"error":{"code":130,"name":"E_INTERRUPTED",)", 0), 0u) << r.out;
    EXPECT_NE(r.out.find(R"("details":{"signal":2,"signal_name":"SIGINT","cleanup":"done"}})"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find(R"("elapsed_s":0.)"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.substr(r.out.size() - 2), "}\n");
}

TEST(RunSignals, SigtermInTextModeGoesToStderr) {
    const auto r = runInChild({}, [](int, char**, Output&) {
        std::raise(SIGTERM);
        return 0;
    });
    EXPECT_EQ(r.code, 130);
    EXPECT_EQ(r.out, "");
    EXPECT_EQ(r.err, "sig: error: Interrupted by SIGTERM\n");
}

TEST(RunSignals, IgnoredSigintStaysIgnored) {
    const auto r = runInChild(
        {"--json"},
        [](int, char**, Output& out) {
            std::raise(SIGINT);  // nohup-style SIG_IGN: the tool keeps running
            out.result()["done"] = true;
            return 0;
        },
        true);
    EXPECT_EQ(r.code, 0);
    EXPECT_NE(r.out.find(R"("ok":true,"result":{"done":true})"), std::string::npos) << r.out;
}

TEST(RunSignals, SignalAfterEnvelopeDoesNotPrintSecondLine) {
    const auto r = runInChild({"--json"}, [](int, char**, Output& out) {
        out.finishOk();
        std::raise(SIGINT);
        return 0;
    });
    EXPECT_EQ(r.code, 130);
    EXPECT_EQ(r.out.find('\n'), r.out.size() - 1) << r.out;  // only the success envelope
    EXPECT_NE(r.out.find(R"("ok":true)"), std::string::npos);
}

TEST(RunSignals, HandlersAreRestoredAfterRun) {
    struct sigaction before {};
    sigaction(SIGINT, nullptr, &before);
    runInProcess("t", {}, [](int, char**, Output&) { return 0; });
    struct sigaction after {};
    sigaction(SIGINT, nullptr, &after);
    EXPECT_EQ(before.sa_handler, after.sa_handler);
}

TEST(RunSignals, SigtermUnderSpecRunGivesEnvelope) {
    int outPipe[2];
    ASSERT_EQ(pipe(outPipe), 0);
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0) {
        dup2(outPipe[1], 1);
        close(outPipe[0]);
        rp::cli::ToolSpec spec("spec", "S");
        spec.addStandardOptions();
        std::string a0 = "spec";
        std::string a1 = "--json";
        char* argv[] = {a0.data(), a1.data(), nullptr};
        _exit(rp::cli::run(spec, 2, argv, [](const rp::cli::Values&, Output&) {
            std::raise(SIGTERM);
            return 0;
        }));
    }
    close(outPipe[1]);
    std::string out;
    char buf[512];
    ssize_t n = 0;
    while ((n = read(outPipe[0], buf, sizeof(buf))) > 0) {
        out.append(buf, static_cast<size_t>(n));
    }
    close(outPipe[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    EXPECT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 130);
    EXPECT_EQ(out.rfind(R"({"schema":"rp-cli/1","tool":"spec","ok":false,"error":{"code":130,"name":"E_INTERRUPTED",)", 0), 0u) << out;
}

TEST(RunSignals, TheFirstSignalStopsWithCleanupTheSecondAtOnce) {
    // first: the body sees it in waitUntil, the cleanup runs, its warning is in the envelope
    auto r = runInChild({"--json"}, [](int, char**, Output& out) {
        out.onCleanup("stop the generator", [&out] { out.warn("generator stopped"); });
        std::raise(SIGINT);
        rp::cli::waitUntil([] { return false; }, rp::cli::Deadline::never(), "the trigger");
        return 0;
    });
    EXPECT_EQ(r.code, 130);
    EXPECT_NE(r.out.find(R"("cleanup":"done"}},"warnings":[{"message":"generator stopped")"), std::string::npos) << r.out;
    // second: at once, no cleanup, the envelope says so
    r = runInChild({"--json"}, [](int, char**, Output& out) {
        out.onCleanup("stop the generator", [&out] { out.warn("generator stopped"); });
        std::raise(SIGTERM);
        std::raise(SIGINT);  // a tool stuck in a long call: the user presses Ctrl+C again
        return 0;
    });
    EXPECT_TRUE(r.exited);
    EXPECT_EQ(r.code, 130);
    EXPECT_NE(r.out.find(R"("message":"Interrupted by SIGINT")"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find(R"("cleanup":"skipped")"), std::string::npos) << r.out;
    EXPECT_EQ(r.out.find("generator stopped"), std::string::npos) << r.out;
    r = runInChild({}, [](int, char**, Output&) {
        std::raise(SIGTERM);
        std::raise(SIGTERM);
        return 0;
    });
    EXPECT_EQ(r.err, "sig: error: Interrupted by SIGTERM (a second signal: no cleanup)\n");
}

TEST(RunCleanup, RunsInEveryEndingLastFirst) {
    std::vector<std::string> order;
    auto r = runInProcess("t", {"--json"}, [&](int, char**, Output& out) {
        out.onCleanup("a", [&] { order.push_back("a"); });
        out.onCleanup("b", [&] { order.push_back("b"); });
        return 0;
    });
    EXPECT_EQ(order, (std::vector<std::string>{"b", "a"}));
    EXPECT_EQ(r.exitCode, 0);
    order.clear();
    r = runInProcess("t", {"--json"}, [&](int, char**, Output& out) -> int {
        out.onCleanup("a", [&] { order.push_back("a"); });
        out.onCleanup("broken", [] { throw std::runtime_error("bus error"); });
        rp::cli::fail(rp::cli::Exit::Hw, "the board failed");
    });
    EXPECT_EQ(order, (std::vector<std::string>{"a"})) << "the next action still runs";
    EXPECT_EQ(r.exitCode, 6);
    EXPECT_NE(r.out.find(R"("warnings":[{"message":"Cleanup 'broken' failed: bus error","details":{"cleanup":"broken"}}])"), std::string::npos) << r.out;
    order.clear();
    r = runInProcess("t", {"--json"}, [&](int, char**, Output& out) -> int {
        out.onCleanup("a", [&] { order.push_back("a"); });
        rp::cli::waitUntil([] { return false; }, rp::cli::Deadline::after(std::chrono::milliseconds(20)), "the trigger");
        return 0;
    });
    EXPECT_EQ(order, (std::vector<std::string>{"a"}));
    EXPECT_EQ(r.exitCode, 5);
    EXPECT_NE(r.out.find(R"("message":"Timed out after 20ms waiting for the trigger")"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find(R"("waiting_for":"the trigger","waited_s":0.0)"), std::string::npos) << r.out;
}
