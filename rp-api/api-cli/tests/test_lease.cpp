#include <gtest/gtest.h>

#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "rp-cli/lease.h"

namespace fs = std::filesystem;
using rp::cli::Exit;
using namespace rp::cli::board;

namespace {

constexpr int64_t kNow = 1764570000;

class Lease : public ::testing::Test {
   protected:
    void SetUp() override {
        m_root = (fs::path(::testing::TempDir()) / ("rp_cli_lease_" + std::to_string(::getpid()) + "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name())).string();
        fs::remove_all(m_root);
    }
    void TearDown() override { fs::remove_all(m_root); }
    auto codeOf(const std::function<void()>& f) -> Exit {
        try {
            f();
        } catch (const rp::cli::CliError& e) {
            return e.error().code;
        }
        return Exit::Ok;
    }
    std::string m_root;
};

auto mode(const fs::path& p) -> unsigned {
    struct stat st {};
    ::stat(p.c_str(), &st);
    return st.st_mode & 0777;
}

}  // namespace

TEST_F(Lease, TakeShowRelease) {
    EXPECT_FALSE(readLease(m_root));
    const auto t = takeLease("alice on host-3", "claude", "loop test", 600, "", m_root, kNow);
    EXPECT_EQ(t.token.size(), 32u);
    EXPECT_FALSE(t.takenOver);
    EXPECT_EQ(t.lease.until, kNow + 600);
    const auto l = readLease(m_root);
    ASSERT_TRUE(l);
    EXPECT_EQ(l->owner, "alice on host-3");
    EXPECT_EQ(l->client, "claude");
    EXPECT_EQ(l->purpose, "loop test");
    EXPECT_EQ(mode(fs::path(m_root) / "run/redpitaya/lease"), 0644u);
    EXPECT_EQ(mode(fs::path(m_root) / "run/redpitaya/lease.token"), 0600u);
    EXPECT_TRUE(isLeaseToken(t.token, m_root));
    EXPECT_FALSE(isLeaseToken("", m_root));
    EXPECT_FALSE(isLeaseToken("0123", m_root));
    EXPECT_EQ(rp::cli::toString(leaseJson(*l, kNow + 100)),
              R"({"owner":"alice on host-3","client":"claude","purpose":"loop test","since":1764570000,"until":1764570600,"active":true,"remaining_s":500})");
    EXPECT_EQ(codeOf([&] { releaseLease("wrong", m_root); }), Exit::Param);
    EXPECT_TRUE(releaseLease(t.token, m_root));
    EXPECT_FALSE(readLease(m_root));
    EXPECT_FALSE(releaseLease(t.token, m_root)) << "nothing to release";
}

TEST_F(Lease, AnotherOwnersLeaseIsBusy) {
    takeLease("alice", "claude", "loop", 600, "", m_root, kNow);
    try {
        takeLease("bob", "", "", 60, "", m_root, kNow + 10);
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Busy);
        EXPECT_NE(e.error().message.find("The board is leased by alice (claude) until "), std::string::npos) << e.error().message;
        EXPECT_NE(e.error().message.find(" for 'loop'"), std::string::npos);
        EXPECT_EQ(e.error().details.at("holder").asString(), "lease");
        EXPECT_EQ(e.error().details.at("remaining_s").asInt(), 590);
        EXPECT_NE(e.error().remedy.find("lease --break"), std::string::npos);
    }
    EXPECT_EQ(readLease(m_root)->owner, "alice") << "unchanged";
}

TEST_F(Lease, TheOwnerTakesAgainAndRenews) {
    const auto t = takeLease("alice", "", "a", 600, "", m_root, kNow);
    const auto again = takeLease("alice", "", "b", 60, t.token, m_root, kNow + 100);
    EXPECT_EQ(again.token, t.token);
    EXPECT_EQ(again.lease.since, kNow) << "the same lease";
    EXPECT_EQ(again.lease.purpose, "b");
    const auto r = renewLease(900, t.token, m_root, kNow + 200);
    EXPECT_EQ(r.until, kNow + 1100);
    EXPECT_EQ(readLease(m_root)->until, kNow + 1100);
    EXPECT_EQ(codeOf([&] { renewLease(900, "other", m_root, kNow + 300); }), Exit::Busy);
}

TEST_F(Lease, AnExpiredLeaseIsTakenOver) {
    const auto old = takeLease("alice", "", "a", 60, "", m_root, kNow);
    const auto t = takeLease("bob", "", "b", 60, "", m_root, kNow + 61);
    ASSERT_TRUE(t.takenOver);
    EXPECT_EQ(t.takenOver->owner, "alice");
    EXPECT_NE(t.token, old.token);
    EXPECT_FALSE(isLeaseToken(old.token, m_root));
    // the old owner can no longer renew
    EXPECT_EQ(codeOf([&] { renewLease(60, old.token, m_root, kNow + 62); }), Exit::Busy);
}

TEST_F(Lease, ExpiredLeaseOfTheCallerRenews) {
    const auto t = takeLease("alice", "", "a", 60, "", m_root, kNow);
    EXPECT_EQ(renewLease(60, t.token, m_root, kNow + 1000).until, kNow + 1060);
    EXPECT_EQ(codeOf([&] { renewLease(60, "x", m_root, kNow + 5000); }), Exit::Param) << "expired and not yours";
    fs::remove_all(m_root);
    EXPECT_EQ(codeOf([&] { renewLease(60, t.token, m_root, kNow); }), Exit::Param) << "no lease";
}

TEST_F(Lease, Ttl) {
    EXPECT_EQ(codeOf([&] { takeLease("a", "", "", 0, "", m_root, kNow); }), Exit::Range);
    EXPECT_EQ(codeOf([&] { takeLease("a", "", "", kLeaseMaxTtl + 1, "", m_root, kNow); }), Exit::Range);
    EXPECT_EQ(codeOf([&] { takeLease("a", "", "", kLeaseMaxTtl, "", m_root, kNow); }), Exit::Ok);
}

TEST_F(Lease, Break) {
    EXPECT_FALSE(breakLease("nothing there", m_root));
    takeLease("alice", "", "a", 600, "", m_root, kNow);
    const auto broken = breakLease("the agent hung", m_root);
    ASSERT_TRUE(broken);
    EXPECT_EQ(broken->owner, "alice");
    EXPECT_FALSE(readLease(m_root));
}

TEST_F(Lease, Holder) {
    const auto t = takeLease("alice", "claude", "loop", 600, "", m_root, kNow);
    EXPECT_TRUE(leaseHolder("", m_root, kNow + 1)) << "a human in the console without the token";
    EXPECT_TRUE(leaseHolder("other", m_root, kNow + 1));
    EXPECT_FALSE(leaseHolder(t.token, m_root, kNow + 1)) << "the owner";
    EXPECT_FALSE(leaseHolder("", m_root, kNow + 600)) << "expired";
}

TEST_F(Lease, OneValuePerLine) {
    takeLease("alice\nuntil=0", "", "two\nlines", 600, "", m_root, kNow);
    const auto l = readLease(m_root);
    EXPECT_EQ(l->owner, "alice until=0");
    EXPECT_EQ(l->until, kNow + 600);
}

TEST_F(Lease, TokenFromTheEnvironment) {
    ::setenv(kLeaseTokenEnv, "abc", 1);
    EXPECT_EQ(callerLeaseToken(), "abc");
    ::unsetenv(kLeaseTokenEnv);
    EXPECT_EQ(callerLeaseToken(), "");
}
