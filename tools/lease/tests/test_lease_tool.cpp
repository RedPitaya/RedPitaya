#include <gtest/gtest.h>

#include <unistd.h>

#include <filesystem>
#include <string>
#include <vector>

#include "lease_body.h"
#include "lease_spec.h"
#include "rp-cli/lease.h"
#include "rp-cli/lint.h"
#include "rp-cli/testing.h"

namespace fs = std::filesystem;

namespace {

class LeaseTool : public ::testing::Test {
   protected:
    void SetUp() override {
        m_root = (fs::path(::testing::TempDir()) / ("lease_tool_" + std::to_string(::getpid()) + "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name())).string();
        fs::remove_all(m_root);
        ::unsetenv(rp::cli::board::kLeaseTokenEnv);
    }
    void TearDown() override {
        fs::remove_all(m_root);
        ::unsetenv(rp::cli::board::kLeaseTokenEnv);
    }
    auto run(const std::vector<std::string>& args) -> rp::cli::testing::RunResult {
        const auto tool = lease::makeLease();
        return rp::cli::testing::runInProcess(tool.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return lease::run(tool, v, out, m_root); });
    }
    static auto has(const std::string& text, const std::string& part) -> bool { return text.find(part) != std::string::npos; }
    // The value of a string key in a JSON line: "token":"..."
    static auto field(const std::string& json, const std::string& key) -> std::string {
        const auto at = json.find("\"" + key + "\":\"");
        if (at == std::string::npos) {
            return "";
        }
        const auto start = at + key.size() + 4;
        return json.substr(start, json.find('"', start) - start);
    }
    std::string m_root;
};

}  // namespace

TEST(LeaseSpec, TableNamesExamples) {
    const auto spec = lease::makeLease().spec;
    EXPECT_TRUE(spec.validate().empty()) << spec.validate().front();
    const auto names = rp::cli::lintNames(spec);
    EXPECT_TRUE(names.empty()) << names.front();
    const auto examples = rp::cli::checkExamples(spec);
    EXPECT_TRUE(examples.empty()) << examples.front();
    EXPECT_EQ(spec.findAction("break")->kindOf(), rp::cli::Kind::Destructive);
    EXPECT_EQ(spec.findAction("show")->kindOf(), rp::cli::Kind::Read);
}

// the examples marked runnable_on_mock, in their order, on the temporary directory
TEST_F(LeaseTool, Examples) {
    const auto tool = lease::makeLease();
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(tool.spec, [&](const rp::cli::Values& v, rp::cli::Output& out) { return lease::run(tool, v, out, m_root); }, &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    ASSERT_EQ(runs.size(), 3u);
    EXPECT_TRUE(has(runs[1].result.out, "\"token\":\"")) << runs[1].result.out;
    EXPECT_TRUE(has(runs[2].result.out, "\"reason\":\"agent_hung\"")) << runs[2].result.out;
}

TEST_F(LeaseTool, TheWholeCycleInJson) {
    auto r = run({"--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"("result":{"leased":false,"owner":null,)")) << r.out;

    r = run({"--take", "--owner", "agent@host", "--client", "claude", "--purpose", "loop test", "--ttl", "600", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    const std::string token = field(r.out, "token");
    EXPECT_EQ(token.size(), 32u) << r.out;
    EXPECT_TRUE(has(r.out, R"("taken_over":null,"owner":"agent@host","client":"claude","purpose":"loop test")")) << r.out;

    // another owner (no token) is turned away, with the holder
    r = run({"--take", "--ttl", "60", "--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_TRUE(has(r.out, R"("holder":"lease")")) << r.out;
    EXPECT_TRUE(has(r.out, "The board is leased by agent@host (claude) until ")) << r.out;

    // the owner renews and releases with the token in the environment
    ::setenv(rp::cli::board::kLeaseTokenEnv, token.c_str(), 1);
    r = run({"--renew", "--ttl", "15min", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"("remaining_s":900)")) << r.out;
    r = run({"--show"});
    EXPECT_TRUE(has(r.out, "Leased by agent@host (claude) for 'loop test' until ")) << r.out;
    EXPECT_TRUE(has(r.out, ", yours")) << r.out;
    r = run({"--release", "--json"});
    EXPECT_TRUE(has(r.out, R"("result":{"released":true})")) << r.out;
    r = run({"--release"});
    EXPECT_EQ(r.out, "Not leased\n");
}

TEST_F(LeaseTool, TextModeTokenAloneOnStdout) {
    const auto r = run({"--take", "--ttl", "60", "--owner", "me"});
    ASSERT_EQ(r.exitCode, 0) << r.err;
    EXPECT_EQ(r.out.size(), 33u) << r.out;  // export RP_LEASE_TOKEN=$(lease --take --ttl 60)
    EXPECT_TRUE(has(r.err, "Leased by me until ")) << r.err;
}

TEST_F(LeaseTool, NeededOptions) {
    auto r = run({"--take", "--json"});
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_TRUE(has(r.out, "--ttl is needed with --take")) << r.out;
    r = run({"--ttl", "99999999", "--take"});
    EXPECT_EQ(r.exitCode, 3) << r.err;
    r = run({"--ttl", "25h", "--take"});
    EXPECT_EQ(r.exitCode, 3) << r.err;
    r = run({"--ttl", "10 min", "--take"});
    EXPECT_EQ(r.exitCode, 2) << r.err;
    r = run({"--renew", "--json"});
    EXPECT_EQ(r.exitCode, 2);
    r = run({"--break", "--json"});
    EXPECT_EQ(r.exitCode, 2);
    EXPECT_TRUE(has(r.out, "--reason is needed with --break")) << r.out;
    // an option of another action
    r = run({"--release", "--ttl", "5"});
    EXPECT_EQ(r.exitCode, 2) << r.err;
}

TEST_F(LeaseTool, BreakAndNotYours) {
    ASSERT_EQ(run({"--take", "--ttl", "600", "--owner", "agent"}).exitCode, 0);
    auto r = run({"--release", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;  // not yours
    EXPECT_TRUE(has(r.out, "lease --break")) << r.out;
    r = run({"--break", "--reason", "the agent hung", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"("broken":{"owner":"agent")")) << r.out;
    EXPECT_TRUE(has(r.out, R"("reason":"the agent hung")")) << r.out;
    EXPECT_EQ(run({}).out, "Not leased\n");
}

TEST_F(LeaseTool, DefaultOwnerFromTheSshSession) {
    ::setenv("SSH_CLIENT", "192.168.1.5 50000 22", 1);
    ::setenv("USER", "root", 1);
    const auto r = run({"--take", "--ttl", "60", "--json"});
    ::unsetenv("SSH_CLIENT");
    EXPECT_TRUE(has(r.out, R"("owner":"root from 192.168.1.5")")) << r.out;
}
