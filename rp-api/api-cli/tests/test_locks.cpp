#include <gtest/gtest.h>

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <filesystem>
#include <thread>

#include "rp-cli/locks.h"

namespace fs = std::filesystem;
using rp::cli::Exit;
using namespace rp::cli::board;

namespace {

class LockDir : public ::testing::Test {
   protected:
    void SetUp() override {
        m_root = (fs::path(::testing::TempDir()) / ("rp_cli_locks_" + std::to_string(::getpid()) + "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name())).string();
        fs::remove_all(m_root);
    }
    void TearDown() override {
        for (const pid_t p : m_children) {
            ::kill(p, SIGKILL);
            ::waitpid(p, nullptr, 0);
        }
        fs::remove_all(m_root);
    }
    // A child process that takes the lock and holds it until killed; returns once it holds it.
    auto holdInChild(const std::string& subsystem, const std::string& tool) -> pid_t {
        int ready[2];
        EXPECT_EQ(::pipe(ready), 0);
        const pid_t pid = ::fork();
        if (pid == 0) {
            ::close(ready[0]);
            try {
                const auto lock = SubsystemLock::take(subsystem, tool, m_root);
                char c = 'y';
                [[maybe_unused]] auto n = ::write(ready[1], &c, 1);
                ::pause();
            } catch (...) {
                char c = 'n';
                [[maybe_unused]] auto n = ::write(ready[1], &c, 1);
            }
            ::_exit(0);
        }
        ::close(ready[1]);
        char c = 0;
        EXPECT_EQ(::read(ready[0], &c, 1), 1);
        ::close(ready[0]);
        EXPECT_EQ(c, 'y') << "the child could not take " << subsystem;
        m_children.push_back(pid);
        return pid;
    }
    auto busyError(const std::string& subsystem, const std::string& tool = "acquire") -> rp::cli::Error {
        try {
            const auto lock = SubsystemLock::take(subsystem, tool, m_root);
        } catch (const rp::cli::CliError& e) {
            return e.error();
        }
        return rp::cli::Error{Exit::Ok, "", "", rp::cli::Json::object()};
    }

    std::string m_root;
    std::vector<pid_t> m_children;
};

}  // namespace

TEST_F(LockDir, TakeAndRelease) {
    {
        const auto a = SubsystemLock::take("fast_adc", "acquire", m_root);
        // the same process again: flock locks belong to the open file, a second open conflicts
        EXPECT_EQ(busyError("fast_adc").code, Exit::Busy);
        EXPECT_EQ(busyError("fast_dac").code, Exit::Ok) << "another subsystem is free";
    }
    EXPECT_EQ(busyError("fast_adc").code, Exit::Ok) << "released with the object";
}

TEST_F(LockDir, AnotherProcessIsNamed) {
    const pid_t child = holdInChild("fast_dac", "generate");
    const auto e = busyError("fast_dac", "generate");
    EXPECT_EQ(e.code, Exit::Busy);
    EXPECT_NE(e.message.find("The fast DAC (generator) is used by 'generate' (pid " + std::to_string(child) + ") since "), std::string::npos) << e.message;
    EXPECT_EQ(e.remedy, "Wait until it ends, or stop it: kill " + std::to_string(child));
    EXPECT_EQ(e.details.at("holder").asString(), "tool");
    EXPECT_EQ(e.details.at("pid").asInt(), child);
    EXPECT_EQ(e.details.at("tool").asString(), "generate");
    EXPECT_FALSE(e.details.at("args").isNull());
    EXPECT_EQ(e.details.at("holders").size(), 1u);
    EXPECT_EQ(busyError("fast_adc").code, Exit::Ok) << "acquire and generate side by side";
}

TEST_F(LockDir, ACrashReleasesTheLock) {
    const pid_t child = holdInChild("dio", "dio");
    EXPECT_EQ(busyError("dio").code, Exit::Busy);
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
    m_children.clear();
    EXPECT_EQ(busyError("dio").code, Exit::Ok) << "the kernel dropped it; the old lines in the file mean nothing";
}

TEST_F(LockDir, TheWholeBoardExcludesEverything) {
    holdInChild("fast_adc", "acquire");
    auto e = busyError("board", "acquire --reset");
    EXPECT_EQ(e.code, Exit::Busy);
    EXPECT_EQ(e.details.at("subsystem").asString(), "fast_adc");
    EXPECT_EQ(e.details.at("wanted").asString(), "board");
    EXPECT_EQ(busyError("fast_dac").code, Exit::Ok);
}

TEST_F(LockDir, TheWholeBoardTakenBlocksEverySubsystem) {
    const pid_t child = holdInChild("board", "acquire");
    for (const auto& s : subsystems()) {
        const auto e = busyError(s);
        EXPECT_EQ(e.code, Exit::Busy) << s;
        EXPECT_EQ(e.details.at("pid").asInt(), child) << s;
    }
    // the status names it once
    const auto holders = lockHolders(m_root);
    ASSERT_EQ(holders.size(), 1u);
    EXPECT_EQ(holders.front().details.at("subsystem").asString(), "board");
    EXPECT_EQ(holders.front().details.at("pid").asInt(), child);
}

TEST_F(LockDir, HoldersFromProcLocksTakeNothing) {
    EXPECT_TRUE(lockHolders(m_root).empty());
    const pid_t a = holdInChild("fast_adc", "acquire");
    const pid_t b = holdInChild("fast_dac", "generate");
    const auto holders = lockHolders(m_root);
    ASSERT_EQ(holders.size(), 2u);  // board is only shared: not a holder
    EXPECT_EQ(holders[0].details.at("subsystem").asString(), "fast_adc");
    EXPECT_EQ(holders[0].details.at("pid").asInt(), a);
    EXPECT_EQ(holders[1].details.at("pid").asInt(), b);
    // reading did not take anything: the subsystems are still busy for others, free ones still free
    EXPECT_EQ(busyError("fast_adc").code, Exit::Busy);
    EXPECT_EQ(busyError("la").code, Exit::Ok);
}

TEST_F(LockDir, Names) {
    EXPECT_EQ(subsystems().size(), 6u);
    EXPECT_EQ(subsystemTitle("slow_analog"), "the slow analog block (inputs and outputs)");
    try {
        SubsystemLock::take("gpu", "x", m_root);
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Internal);
    }
}

TEST_F(LockDir, Moves) {
    auto a = SubsystemLock::take("la", "la", m_root);
    SubsystemLock b = std::move(a);
    EXPECT_EQ(busyError("la").code, Exit::Busy);
    {
        SubsystemLock c = std::move(b);
    }
    EXPECT_EQ(busyError("la").code, Exit::Ok);
}
