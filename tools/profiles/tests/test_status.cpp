#include <gtest/gtest.h>

#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "hw_profiles_fake.h"
#include "profiles_spec.h"
#include "rp-cli/lease.h"
#include "rp-cli/locks.h"
#include "rp-cli/testing.h"
#include "text_mode.h"

namespace fs = std::filesystem;

namespace {

// The files of a board that --status reads (rp-cli fpga.h), in a temporary directory.
class Status : public ::testing::Test {
   protected:
    void SetUp() override {
        fake::reset();
        ::unsetenv(rp::cli::board::kLeaseTokenEnv);
        m_root = (fs::path(::testing::TempDir()) / ("profiles_status_" + std::to_string(::getpid()) + "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name())).string();
        fs::remove_all(m_root);
        write("opt/redpitaya/fpga/z10_125/v0.94/fpga.bin", "");
        write("opt/redpitaya/fpga/z10_125/logic/fpga.bin", "");
        image("v0.94");
        ports({});
    }
    void TearDown() override { fs::remove_all(m_root); }

    auto write(const std::string& rel, const std::string& text) -> void {
        const fs::path p = fs::path(m_root) / rel;
        fs::create_directories(p.parent_path());
        std::ofstream(p) << text;
    }
    auto image(const std::string& name) -> void {
        write("tmp/loaded_fpga.inf", name);
        write("configfs/device-tree/overlays/Full/status", "applied\n");
    }
    auto ports(std::initializer_list<int> list) -> void {
        std::string text = "  sl  local_address rem_address   st\n";
        for (const int p : list) {
            char line[128];
            std::snprintf(line, sizeof(line), "   0: 00000000:%04X 00000000:0000 0A 0\n", p);
            text += line;
        }
        write("proc/net/tcp", text);
    }
    auto run(const std::vector<std::string>& args) -> rp::cli::testing::RunResult {
        const auto p = profiles::makeProfiles();
        return rp::cli::testing::runInProcess(p.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return profiles::dispatch(p, v, out, m_root); });
    }
    static auto has(const std::string& text, const std::string& part) -> bool { return text.find(part) != std::string::npos; }

    std::string m_root;
};

}  // namespace

TEST_F(Status, Idle) {
    auto r = run({"--status", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"("result":{"fpga":{"image":"v0.94","base":"v0.94","md5":null,"loaded_at":null,"custom":false,"applied":true},)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("web_app":{"running":false,"id":null,"title":null,"since":null},"services":{"scpi":false,"streaming":false},)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("lease":{"owner":null,)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("locks":[],"free":true,"holders":[]})")) << r.out;
    r = run({"--status"});
    EXPECT_EQ(r.out,
              "FPGA image:  v0.94 (applied)\nWeb app:     none\nSCPI server: stopped\nStreaming:   stopped\nLease:       none\nLocks:       none\nFor v0.94:   free\n");
}

TEST_F(Status, AWebApplicationAndTheScpiServer) {
    ports({9002, 5000});
    write("run/redpitaya/web_app", "app=scopegenpro\nsince=1764570000\n");
    write("opt/redpitaya/www/apps/scopegenpro/info/info.json", "{\"name\": \"Oscilloscope\"}");
    auto r = run({"--status", "--json"});
    EXPECT_EQ(r.exitCode, 0) << "a report, not a failure";
    EXPECT_TRUE(has(r.out, R"("web_app":{"running":true,"id":"scopegenpro","title":"Oscilloscope","since":1764570000})")) << r.out;
    EXPECT_TRUE(has(r.out, R"("services":{"scpi":true,"streaming":false})")) << r.out;
    EXPECT_TRUE(has(r.out, R"("free":false,"holders":[{"holder":"web_app")")) << r.out;
    EXPECT_TRUE(has(r.out, R"("holder":"service","unit":"redpitaya_scpi.service")")) << r.out;
    r = run({"--status"});
    EXPECT_TRUE(has(r.out, "Web app:     Oscilloscope (scopegenpro) since ")) << r.out;
    EXPECT_TRUE(has(r.out, "SCPI server: running\n")) << r.out;
    EXPECT_TRUE(has(r.out, "For v0.94:   busy: The FPGA is used by the web application 'Oscilloscope' (scopegenpro)\n")) << r.out;
}

TEST_F(Status, LeaseAndLocks) {
    const auto t = rp::cli::board::takeLease("agent on host-1", "claude", "loop", 600, "", m_root);
    const auto lock = rp::cli::board::SubsystemLock::take("fast_dac", "generate", m_root);  // this process: not listed
    auto r = run({"--status", "--json"});
    EXPECT_TRUE(has(r.out, R"("lease":{"owner":"agent on host-1","client":"claude","purpose":"loop",)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("yours":false},"locks":[],"free":false,"holders":[{"owner":"agent on host-1")")) << r.out;
    ::setenv(rp::cli::board::kLeaseTokenEnv, t.token.c_str(), 1);
    r = run({"--status", "--json"});
    EXPECT_TRUE(has(r.out, R"("yours":true},"locks":[],"free":true,"holders":[]})")) << r.out;
    r = run({"--status"});
    EXPECT_TRUE(has(r.out, "Lease:       agent on host-1 (claude) for 'loop' until ")) << r.out;
    EXPECT_TRUE(has(r.out, " s left), yours\n")) << r.out;
    ::unsetenv(rp::cli::board::kLeaseTokenEnv);
}

TEST_F(Status, ACustomImageAndAnotherOne) {
    image("v0.94_custom");
    write("tmp/update_fpga.txt", "FPGA md5sum: abc123  /opt/v0.94/fpga.bin\nMon Dec  1 06:40:12 UTC 2026\n");
    auto r = run({"--status"});
    EXPECT_TRUE(has(r.out, "FPGA image:  v0.94_custom (applied), a custom image md5 abc123\n")) << r.out;
    EXPECT_TRUE(has(r.out, "For v0.94:   free\n")) << r.out;
    image("logic");
    r = run({"--status", "--json"});
    EXPECT_TRUE(has(r.out, R"("free":false,"holders":[{"holder":"fpga_image","loaded":"logic")")) << r.out;
}
