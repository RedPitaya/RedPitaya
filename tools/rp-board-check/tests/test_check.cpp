// rp-board-check on a board as a directory tree: who holds the board for a program that loads an image.

#include <gtest/gtest.h>

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "check_body.h"
#include "check_spec.h"
#include "rp-cli/describe.h"
#include "rp-cli/lease.h"
#include "rp-cli/lint.h"
#include "rp-cli/locks.h"
#include "rp-cli/testing.h"

namespace fs = std::filesystem;
namespace board = rp::cli::board;

namespace {

class Tree {
   public:
    Tree() : m_root(fs::path(::testing::TempDir()) / ("rp_board_check_" + std::to_string(::getpid()) + "_" + std::to_string(++s_count))) {
        fs::remove_all(m_root);
        for (const char* image : {"v0.94", "stream_app", "logic"}) {
            write("opt/redpitaya/fpga/z10_125/" + std::string(image) + "/fpga.bin", "");
        }
        ports({});
        write("proc/net/tcp6", kHeader);
        image("v0.94");
    }
    ~Tree() { fs::remove_all(m_root); }
    auto root() const -> std::string { return m_root.string(); }
    auto path(const std::string& rel) const -> std::string { return (m_root / rel).string(); }
    auto write(const std::string& rel, const std::string& text) -> void {
        const fs::path p = m_root / rel;
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    auto image(const std::string& name) -> void {
        write("tmp/loaded_fpga.inf", name);
        write("configfs/device-tree/overlays/Full/status", "applied\n");
    }
    auto ports(std::initializer_list<int> list) -> void {
        std::string text = kHeader;
        for (const int p : list) {
            char line[200];
            std::snprintf(line, sizeof(line), "   0: 00000000:%04X 00000000:0000 0A 00000000:00000000 00:00000000 00000000     0        0 3336 1 c6b78f00 100 0 0 10 0\n", p);
            text += line;
        }
        write("proc/net/tcp", text);
    }

   private:
    static inline const std::string kHeader = "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n";
    static inline int s_count = 0;
    fs::path m_root;
};

auto runCheck(const Tree& t, const std::vector<std::string>& args) -> rp::cli::testing::RunResult {
    const auto c = boardcheck::makeCheck();
    return rp::cli::testing::runInProcess(c.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return boardcheck::run(c, v, out, t.root()); });
}

auto readFile(const std::string& path) -> std::string {
    std::ifstream in(path);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

}  // namespace

TEST(BoardCheck, Table) {
    const auto c = boardcheck::makeCheck();
    const auto problems = rp::cli::testing::checkDescribe(rp::cli::describe(c.spec));
    EXPECT_TRUE(problems.empty()) << problems.front();
    const auto names = rp::cli::lintNames(c.spec);
    EXPECT_TRUE(names.empty()) << names.front();
    const auto examples = rp::cli::checkExamples(c.spec);
    EXPECT_TRUE(examples.empty()) << examples.front();
}

TEST(BoardCheck, FreeWhateverImageIsLoaded) {
    Tree t;
    t.image("logic");
    const auto r = runCheck(t, {"--image", "stream_app", "--for", "the streaming server", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_NE(r.out.find("\"free\":true"), std::string::npos);
    EXPECT_NE(r.out.find("\"image\":\"logic\""), std::string::npos);
    EXPECT_NE(r.out.find("\"holders\":[]"), std::string::npos);
}

TEST(BoardCheck, ServersAndApplications) {
    Tree t;
    t.ports({5000});
    auto r = runCheck(t, {"--image", "stream_app", "--for", "the streaming server", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_NE(r.out.find("SCPI server"), std::string::npos);
    EXPECT_NE(r.out.find("the streaming server can not take the FPGA"), std::string::npos);
    t.ports({18900, 18901});
    r = runCheck(t, {"--image", "v0.94", "--for", "the SCPI server", "--json"});
    EXPECT_EQ(r.exitCode, 4);
    EXPECT_NE(r.out.find("streaming server"), std::string::npos) << r.out;
    t.ports({9002});
    t.write("run/redpitaya/web_app", "scopegenpro\n");
    r = runCheck(t, {"--image", "stream_app", "--json"});
    EXPECT_EQ(r.exitCode, 4);
    EXPECT_NE(r.out.find("\"holder\":\"web_app\""), std::string::npos) << r.out;
}

TEST(BoardCheck, AToolOfAnotherProcess) {
    Tree t;
    int ready[2];
    ASSERT_EQ(::pipe(ready), 0);
    const pid_t child = ::fork();
    if (child == 0) {
        ::close(ready[0]);
        const auto lock = board::SubsystemLock::take("la", "rp-la", t.root());
        char c = 'y';
        [[maybe_unused]] auto n = ::write(ready[1], &c, 1);
        ::pause();
        ::_exit(0);
    }
    ::close(ready[1]);
    char c = 0;
    ASSERT_EQ(::read(ready[0], &c, 1), 1);
    ::close(ready[0]);
    const auto r = runCheck(t, {"--image", "stream_app", "--json"});
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_NE(r.out.find("rp-la"), std::string::npos) << r.out;
    EXPECT_EQ(runCheck(t, {"--image", "stream_app", "--json"}).exitCode, 0) << "free once the tool is gone";
}

TEST(BoardCheck, LeaseAndTheOwnersTokenFile) {
    Tree t;
    const auto info = board::takeLease("agent@host", "", "test", 600, "", t.root());
    auto r = runCheck(t, {"--image", "stream_app", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_NE(r.out.find("agent@host"), std::string::npos);
    const std::string tokenFile = t.path("run/redpitaya/streaming/start_token");
    t.write("run/redpitaya/streaming/start_token", info.token + "\n");
    r = runCheck(t, {"--image", "stream_app", "--token-file", tokenFile, "--json"});
    ::unsetenv(board::kLeaseTokenEnv);
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_FALSE(fs::exists(tokenFile)) << "read once";
}

TEST(BoardCheck, Report) {
    Tree t;
    const std::string report = t.path("run/redpitaya/streaming/start_check.json");
    fs::create_directories(fs::path(report).parent_path());
    auto r = runCheck(t, {"--image", "stream_app", "--report", report});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_NE(readFile(report).find("\"free\":true"), std::string::npos);
    t.ports({5000});
    r = runCheck(t, {"--image", "stream_app", "--report", report});
    EXPECT_EQ(r.exitCode, 4);
    const auto text = readFile(report);
    EXPECT_NE(text.find("\"free\":false"), std::string::npos) << text;
    EXPECT_NE(text.find("SCPI"), std::string::npos) << "the reason for nginx";
    EXPECT_EQ(runCheck(t, {"--json"}).exitCode, 2) << "--image is needed";
}

// the examples marked runnable_on_mock on an empty tree: the board is free
TEST(BoardCheck, Examples) {
    Tree t;
    const auto c = boardcheck::makeCheck();
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(c.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return boardcheck::run(c, v, out, t.root()); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 1u);
}
