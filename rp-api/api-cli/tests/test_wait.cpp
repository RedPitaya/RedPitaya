#include <gtest/gtest.h>

#include <chrono>
#include <csignal>

#include "rp-cli/describe.h"
#include "rp-cli/parse.h"
#include "rp-cli/testing.h"
#include "rp-cli/wait.h"

using namespace std::chrono_literals;
using rp::cli::Deadline;
using rp::cli::Exit;

namespace {

auto codeOf(const std::function<void()>& f) -> Exit {
    try {
        f();
    } catch (const rp::cli::CliError& e) {
        return e.error().code;
    }
    return Exit::Ok;
}

}  // namespace

TEST(Wait, Deadline) {
    const auto d = Deadline::after(50ms);
    EXPECT_FALSE(d.expired());
    EXPECT_LE(d.remaining(), 50ms);
    EXPECT_GT(d.remaining(), 0ms);
    EXPECT_FALSE(Deadline::never().expired());
    EXPECT_EQ(Deadline::never().remaining(), std::chrono::nanoseconds::max());
    rp::cli::Duration inf;
    inf.infinite = true;
    EXPECT_TRUE(Deadline::after(inf).isNever());
    EXPECT_TRUE(Deadline::after(0ns).expired());
}

TEST(Wait, ReadyAtOnceOrLater) {
    rp::cli::detail::resetSignal();
    EXPECT_EQ(codeOf([] { rp::cli::waitUntil([] { return true; }, Deadline::after(0ns), "x"); }), Exit::Ok) << "ready before the deadline is looked at";
    int calls = 0;
    const auto start = std::chrono::steady_clock::now();
    rp::cli::waitUntil([&] { return ++calls == 5; }, Deadline::after(1s), "x", 2ms);
    EXPECT_EQ(calls, 5);
    EXPECT_LT(std::chrono::steady_clock::now() - start, 500ms);
}

TEST(Wait, Timeout) {
    rp::cli::detail::resetSignal();
    try {
        rp::cli::waitUntil([] { return false; }, Deadline::after(30ms), "the end of the burst", 5ms);
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Timeout);
        EXPECT_EQ(e.error().message, "Timed out after 30ms waiting for the end of the burst");
        EXPECT_EQ(e.error().details.at("waiting_for").asString(), "the end of the burst");
        EXPECT_GE(e.error().details.at("waited_s").asDouble(), 0.03);
        EXPECT_DOUBLE_EQ(e.error().details.at("timeout_s").asDouble(), 0.03);
    }
}

TEST(Wait, Interrupted) {
    rp::cli::detail::noteSignal(SIGTERM);
    EXPECT_TRUE(rp::cli::interrupted());
    try {
        rp::cli::waitUntil([] { return false; }, Deadline::never(), "the trigger");
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Interrupted);
        EXPECT_EQ(e.error().details.at("signal_name").asString(), "SIGTERM");
        EXPECT_EQ(e.error().details.at("cleanup").asString(), "done");
    }
    EXPECT_EQ(codeOf([] { rp::cli::checkInterrupted(); }), Exit::Interrupted);
    rp::cli::detail::resetSignal();
    EXPECT_EQ(codeOf([] { rp::cli::checkInterrupted(); }), Exit::Ok);
}

TEST(Wait, TimeoutOption) {
    rp::cli::ToolSpec spec("acq", "Acquire");
    spec.addTimeoutOption("10s");
    spec.addStandardOptions();
    EXPECT_TRUE(spec.validate().empty()) << spec.validate().front();
    const auto d = rp::cli::describe(spec);
    EXPECT_TRUE(rp::cli::testing::checkDescribe(d).empty());
    const auto& o = d.at("options").at(0);
    EXPECT_EQ(o.at("name").asString(), "timeout");
    EXPECT_EQ(o.at("type").asString(), "duration");
    EXPECT_EQ(o.at("default").asDouble(), 10.0);
    EXPECT_TRUE(o.at("infinite").asBool());
    std::string a0 = "acq";
    std::string a1 = "--timeout";
    std::string a2 = "inf";
    char* argv[] = {a0.data(), a1.data(), a2.data(), nullptr};
    const auto v = rp::cli::parse(spec, 3, argv);
    EXPECT_TRUE(Deadline::after(v.get<rp::cli::Duration>("timeout")).isNever());
}
