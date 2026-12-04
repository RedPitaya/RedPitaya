#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "rp-cli/fpga.h"
#include "rp-cli/lease.h"
#include "rp-cli/locks.h"

#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#include "rp-cli/testing.h"

namespace fs = std::filesystem;
using rp::cli::Exit;
using namespace rp::cli::board;

namespace {

// A board as a directory tree: the files fpga.h reads.
class Board {
   public:
    Board() : m_root(fs::path(::testing::TempDir()) / ("rp_cli_fpga_" + std::to_string(++s_count))) {
        fs::remove_all(m_root);
        for (const char* image : {"v0.94", "logic", "stream_app", "barebones"}) {
            write("opt/redpitaya/fpga/z20_125_ll/" + std::string(image) + "/fpga.bin", "");
        }
        write("proc/net/tcp", kHeader + listen(22) + listen(80));
        write("proc/net/tcp6", kHeader);
    }
    ~Board() { fs::remove_all(m_root); }

    auto root() const -> std::string { return m_root.string(); }
    auto write(const std::string& rel, const std::string& text) -> void {
        const fs::path p = m_root / rel;
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    auto image(const std::string& name, bool applied = true) -> void {
        write("tmp/loaded_fpga.inf", name);  // overlay.sh writes it without a newline
        write("configfs/device-tree/overlays/Full/status", applied ? "applied\n" : "unapplied\n");
    }
    auto ports(std::initializer_list<int> list) -> void {
        std::string text = kHeader + listen(22);
        for (const int p : list) {
            text += listen(p);
        }
        write("proc/net/tcp", text);
    }
    static auto listen(int port, const char* state = "0A") -> std::string {
        char line[200];
        std::snprintf(line, sizeof(line), "   0: 00000000:%04X 00000000:0000 %s 00000000:00000000 00:00000000 00000000     0        0 3336 1 c6b78f00 100 0 0 10 0\n", port, state);
        return line;
    }

   private:
    static inline const std::string kHeader = "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n";
    static inline int s_count = 0;
    fs::path m_root;
};

auto busy(const Board& b, const char* needed = "v0.94") -> rp::cli::Error {
    try {
        requireFpga(needed, "acquire", nullptr, b.root());
    } catch (const rp::cli::CliError& e) {
        return e.error();
    }
    return rp::cli::Error{Exit::Ok, "", "", rp::cli::Json::object()};
}

}  // namespace

TEST(Fpga, IdleBoardWithTheRightImage) {
    Board b;
    b.image("v0.94");
    const auto st = readFpgaState(b.root());
    EXPECT_EQ(st.image.value_or(""), "v0.94");
    EXPECT_EQ(st.base.value_or(""), "v0.94");
    EXPECT_FALSE(st.custom);
    EXPECT_TRUE(st.applied);
    EXPECT_FALSE(st.webApp);
    EXPECT_FALSE(st.scpi);
    EXPECT_FALSE(st.streaming);
    EXPECT_TRUE(fpgaHolders(st, "v0.94", "acquire").empty());
    EXPECT_EQ(busy(b).code, Exit::Ok);
}

TEST(Fpga, WebApplicationWithItsName) {
    Board b;
    b.image("v0.94");
    b.ports({9002, 9900, 9091});
    b.write("run/redpitaya/web_app", "app=scopegenpro\nsince=1764570000\n");
    b.write("opt/redpitaya/www/apps/scopegenpro/info/info.json", "{\n    \"name\": \"Oscilloscope\",\n    \"version\": \"3.04-918\"\n}\n");
    const auto e = busy(b);
    EXPECT_EQ(e.code, Exit::Busy);
    EXPECT_EQ(e.message, "The FPGA is used by the web application 'Oscilloscope' (scopegenpro)");
    EXPECT_NE(e.remedy.find("bazaar?stop=scopegenpro"), std::string::npos) << e.remedy;
    EXPECT_EQ(e.details.at("holder").asString(), "web_app");
    EXPECT_EQ(e.details.at("app").asString(), "scopegenpro");
    EXPECT_EQ(e.details.at("since").asInt(), 1764570000);
    EXPECT_EQ(e.details.at("holders").size(), 1u);
    EXPECT_EQ(e.details.at("needed").asString(), "v0.94");
}

TEST(Fpga, WebApplicationWithoutTheStateFile) {
    // a build whose bazaar does not write run/redpitaya/web_app: busy, without the name
    Board b;
    b.image("v0.94");
    b.ports({9002});
    const auto e = busy(b);
    EXPECT_EQ(e.code, Exit::Busy);
    EXPECT_EQ(e.message, "The FPGA is used by a web application (its name is not known on this build)");
    EXPECT_TRUE(e.details.at("app").isNull());
}

TEST(Fpga, MainMenuIsAHolderToo) {
    Board b;
    b.image("v0.94");
    b.ports({9002});
    b.write("run/redpitaya/web_app", "app=main_menu\nsince=5\n");
    EXPECT_EQ(busy(b).message, "The FPGA is used by the web application 'Main page and settings' (main_menu)");
}

TEST(Fpga, AStaleStateFileWithoutThePortIsNoHolder) {
    // the port is the signal; the file only names the application
    Board b;
    b.image("v0.94");
    b.ports({9091});  // stays open after an application stopped
    b.write("run/redpitaya/web_app", "app=scopegenpro\n");
    EXPECT_EQ(busy(b).code, Exit::Ok);
}

TEST(Fpga, Services) {
    Board b;
    b.image("stream_app");
    b.ports({5000, 18900, 18901});
    const auto st = readFpgaState(b.root());
    EXPECT_TRUE(st.scpi);
    EXPECT_TRUE(st.streaming);
    const auto e = busy(b);
    EXPECT_EQ(e.message, "The SCPI server (redpitaya_scpi.service) is running");
    ASSERT_EQ(e.details.at("holders").size(), 3u);  // scpi, streaming, the image
    EXPECT_EQ(e.details.at("holders").at(1).at("unit").asString(), "redpitaya_streaming.service");
    EXPECT_EQ(e.details.at("holders").at(2).at("holder").asString(), "fpga_image");
    EXPECT_EQ(e.details.at("image").asString(), "stream_app");
    // any one of the streaming ports
    Board c;
    c.image("stream_app");
    c.ports({18903});
    EXPECT_TRUE(readFpgaState(c.root()).streaming);
    EXPECT_FALSE(readFpgaState(c.root()).scpi);
}

TEST(Fpga, AnotherImageLeftBehind) {
    Board b;
    b.image("logic");  // la_pro stopped, its image stays
    const auto e = busy(b);
    EXPECT_EQ(e.code, Exit::Busy);
    EXPECT_EQ(e.message, "The loaded FPGA image is 'logic', acquire needs 'v0.94'");
    EXPECT_EQ(e.remedy, "Load it: /opt/redpitaya/sbin/overlay.sh v0.94 (or run acquire with --load-fpga)");
    EXPECT_EQ(e.details.at("loaded").asString(), "logic");
    EXPECT_EQ(busy(b, "logic").code, Exit::Ok);
}

TEST(Fpga, NoImage) {
    Board b;
    EXPECT_EQ(busy(b).message, "No FPGA image is loaded, acquire needs 'v0.94'");
    b.image("v0.94", false);
    const auto e = busy(b);
    EXPECT_EQ(e.message, "No FPGA image is loaded, acquire needs 'v0.94'");
    EXPECT_FALSE(e.details.at("applied").asBool());
}

TEST(Fpga, CustomImagePassesWithAWarning) {
    Board b;
    b.image("v0.94_custom_custom");
    b.write("tmp/update_fpga.txt", "Time taken to load BIN is 327.000000 Milli Seconds\nBIN FILE loaded through FPGA manager successfully\n"
                                   "FPGA md5sum: 0123456789abcdef0123456789abcdef  /opt/v0.94/fpga.bin\nMon Dec  1 06:40:12 UTC 2026\n");
    const auto st = readFpgaState(b.root());
    EXPECT_TRUE(st.custom);
    EXPECT_EQ(st.base.value_or(""), "v0.94");
    EXPECT_EQ(st.md5.value_or(""), "0123456789abcdef0123456789abcdef");
    EXPECT_EQ(st.loadedAt.value_or(""), "Mon Dec  1 06:40:12 UTC 2026");

    rp::cli::ToolSpec spec("acquire", "Test");
    spec.addStandardOptions();
    const auto r = rp::cli::testing::runInProcess(spec, {"--json"}, [&](const rp::cli::Values&, rp::cli::Output& out) {
        requireFpga("v0.94", "acquire", &out, b.root());
        return 0;
    });
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("A custom FPGA image is loaded ('v0.94_custom_custom', md5 0123456789abcdef0123456789abcdef): taken as 'v0.94'"), std::string::npos) << r.out;
    // a custom image of another one is still another image
    Board c;
    c.image("logic_custom");
    EXPECT_EQ(busy(c).details.at("loaded").asString(), "logic_custom");
}

TEST(Fpga, ImageNamesWithUnderscores) {
    Board b;
    b.image("stream_app");
    auto st = readFpgaState(b.root());
    EXPECT_FALSE(st.custom);
    EXPECT_EQ(st.base.value_or(""), "stream_app");
    b.image("stream_app_custom");
    st = readFpgaState(b.root());
    EXPECT_TRUE(st.custom);
    EXPECT_EQ(st.base.value_or(""), "stream_app");
    b.image("something_else");
    st = readFpgaState(b.root());
    EXPECT_FALSE(st.base);
    EXPECT_EQ(busy(b).details.at("loaded").asString(), "something_else");
}

TEST(Fpga, BusyEnvelope) {
    Board b;
    b.image("v0.94");
    b.ports({9002});
    rp::cli::ToolSpec spec("acquire", "Test");
    spec.exitCodes({Exit::Busy});
    spec.addStandardOptions();
    const auto r = rp::cli::testing::runInProcess(spec, {"--json"}, [&](const rp::cli::Values&, rp::cli::Output& out) {
        requireFpga("v0.94", "acquire", &out, b.root());
        return 0;
    });
    EXPECT_EQ(r.exitCode, 4);
    EXPECT_NE(r.out.find(R"x("code":4,"name":"E_BUSY","message":"The FPGA is used by a web application (its name is not known on this build)")x"), std::string::npos) << r.out;
}

TEST(Fpga, StateJson) {
    Board b;
    b.image("v0.94");
    b.ports({9002});
    b.write("run/redpitaya/web_app", "app=la_pro\nsince=7\n");
    const auto j = fpgaStateJson(readFpgaState(b.root()));
    EXPECT_EQ(rp::cli::toString(j),
              R"({"image":"v0.94","base":"v0.94","custom":false,"applied":true,"md5":null,"loaded_at":null,"web_app":{"id":"la_pro","title":null,"since":7},"scpi":false,"streaming":false,"lease":null,"lease_is_yours":false,"locks":[]})");
}

TEST(Fpga, ListeningPorts) {
    const std::string text = "  sl  local_address rem_address   st\n" + std::string("   0: 0100007F:2328 00000000:0000 0A 0\n") +
                             "   1: 0100007F:2329 0100007F:B5C2 01 0\n"                                  // established
                             "   0: 00000000000000000000000000000000:232A 00000000000000000000000000000000:0000 0A 0\n"  // IPv6
                             "garbage\n";
    EXPECT_EQ(rp::cli::board::detail::listeningPorts(text), (std::vector<uint16_t>{9000, 9002}));
    EXPECT_TRUE(rp::cli::board::detail::listeningPorts("").empty());
}

TEST(Fpga, TheRealBoardRootDoesNotThrow) {
    // on the build host: no image, nothing listens on 9002 most likely; it only must not throw
    EXPECT_NO_THROW(readFpgaState("/"));
}

TEST(Fpga, LeaseComesFirst) {
    Board b;
    b.image("v0.94");
    b.ports({9002});
    ::unsetenv(kLeaseTokenEnv);
    const auto t = takeLease("alice on host-3", "claude", "loop test", 600, "", b.root());
    auto e = busy(b);
    EXPECT_EQ(e.details.at("holder").asString(), "lease");
    EXPECT_NE(e.message.find("The board is leased by alice on host-3 (claude) until "), std::string::npos) << e.message;
    ASSERT_EQ(e.details.at("holders").size(), 2u);
    EXPECT_EQ(e.details.at("holders").at(1).at("holder").asString(), "web_app");
    // the owner (its token in the environment) is held only by the web application
    ::setenv(kLeaseTokenEnv, t.token.c_str(), 1);
    e = busy(b);
    EXPECT_EQ(e.details.at("holder").asString(), "web_app");
    EXPECT_TRUE(readFpgaState(b.root()).leaseIsCallers);
    ::unsetenv(kLeaseTokenEnv);
    const auto j = fpgaStateJson(readFpgaState(b.root()));
    EXPECT_EQ(j.at("lease").at("owner").asString(), "alice on host-3");
    EXPECT_FALSE(j.at("lease_is_yours").asBool());
}

TEST(Fpga, AnotherProcessWithTheWholeBoard) {
    Board b;
    b.image("v0.94");
    int ready[2];
    ASSERT_EQ(::pipe(ready), 0);
    const pid_t child = ::fork();
    if (child == 0) {
        ::close(ready[0]);
        const auto lock = SubsystemLock::take("board", "acquire", b.root());
        char c = 'y';
        [[maybe_unused]] auto n = ::write(ready[1], &c, 1);
        ::pause();
        ::_exit(0);
    }
    ::close(ready[1]);
    char c = 0;
    ASSERT_EQ(::read(ready[0], &c, 1), 1);
    ::close(ready[0]);
    const auto e = busy(b);
    EXPECT_EQ(e.details.at("holder").asString(), "tool");
    EXPECT_EQ(e.details.at("subsystem").asString(), "board");
    EXPECT_EQ(e.details.at("pid").asInt(), child);
    EXPECT_EQ(fpgaStateJson(readFpgaState(b.root())).at("locks").size(), 1u);
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
    EXPECT_EQ(busy(b).code, Exit::Ok);
}

TEST(Fpga, OwnSubsystemLockIsNoHolder) {
    Board b;
    b.image("v0.94");
    const auto lock = SubsystemLock::take("fast_adc", "acquire", b.root());
    EXPECT_EQ(busy(b).code, Exit::Ok);
    EXPECT_TRUE(readFpgaState(b.root()).locks.empty()) << "this process's own lock";
}

namespace {

auto loadError(const Board& b, const char* image, const CommandRunner& run) -> rp::cli::Error {
    try {
        loadFpga(image, "rp-la", nullptr, b.root(), run);
    } catch (const rp::cli::CliError& e) {
        return e.error();
    }
    return rp::cli::Error{Exit::Ok, "", "", rp::cli::Json::object()};
}

}  // namespace

TEST(LoadFpga, NothingToDoWhenLoaded) {
    Board b;
    b.image("logic");
    int calls = 0;
    std::optional<std::string> previous = "x";
    const auto st = loadFpga("logic", "rp-la", &previous, b.root(), [&](const std::vector<std::string>&) {
        ++calls;
        return CommandResult{0, ""};
    });
    EXPECT_EQ(calls, 0);
    EXPECT_FALSE(previous.has_value());
    EXPECT_EQ(st.image.value_or(""), "logic");
}

TEST(LoadFpga, LoadsWithTheWholeBoardLocked) {
    Board b;
    b.image("v0.94");
    std::vector<std::string> argv;
    bool lockedDuringLoad = false;
    std::optional<std::string> previous;
    const auto st = loadFpga("logic", "rp-la", &previous, b.root(), [&](const std::vector<std::string>& a) {
        argv = a;
        try {
            SubsystemLock::take("fast_adc", "acquire", b.root());
        } catch (const rp::cli::CliError& e) {
            lockedDuringLoad = e.error().code == Exit::Busy;
        }
        b.image("logic");
        return CommandResult{0, "ok"};
    });
    ASSERT_EQ(argv.size(), 2u);
    EXPECT_EQ(fs::path(argv[0]).filename(), "overlay.sh");
    EXPECT_EQ(argv[1], "logic");
    EXPECT_TRUE(lockedDuringLoad) << "no tool may start while the image changes";
    EXPECT_EQ(previous.value_or(""), "v0.94");
    EXPECT_EQ(st.image.value_or(""), "logic");
    EXPECT_NO_THROW(SubsystemLock::take("la", "rp-la", b.root())) << "the board lock is released after the load";
}

TEST(LoadFpga, HoldersStopIt) {
    Board b;
    b.image("v0.94");
    b.ports({9002});
    b.write("run/redpitaya/web_app", "scopegenpro\n");
    int calls = 0;
    const auto e = loadError(b, "logic", [&](const std::vector<std::string>&) {
        ++calls;
        return CommandResult{0, ""};
    });
    EXPECT_EQ(e.code, Exit::Busy);
    EXPECT_EQ(e.details.at("holder").asString(), "web_app");
    EXPECT_EQ(calls, 0);
}

TEST(LoadFpga, AToolOnTheOldImageStopsIt) {
    Board b;
    b.image("v0.94");
    int ready[2];
    ASSERT_EQ(::pipe(ready), 0);
    const pid_t child = ::fork();
    if (child == 0) {
        ::close(ready[0]);
        const auto lock = SubsystemLock::take("fast_dac", "rp-generate", b.root());
        char c = 'y';
        [[maybe_unused]] auto n = ::write(ready[1], &c, 1);
        ::pause();
        ::_exit(0);
    }
    ::close(ready[1]);
    char c = 0;
    ASSERT_EQ(::read(ready[0], &c, 1), 1);
    ::close(ready[0]);
    int calls = 0;
    const auto e = loadError(b, "logic", [&](const std::vector<std::string>&) {
        ++calls;
        return CommandResult{0, ""};
    });
    ::kill(child, SIGKILL);
    ::waitpid(child, nullptr, 0);
    EXPECT_EQ(e.code, Exit::Busy);
    EXPECT_EQ(e.details.at("subsystem").asString(), "fast_dac");
    EXPECT_EQ(calls, 0);
}

TEST(LoadFpga, UnknownImage) {
    Board b;
    b.image("v0.94");
    EXPECT_EQ(loadError(b, "nosuch", [](const std::vector<std::string>&) { return CommandResult{0, ""}; }).code, Exit::Param);
}

TEST(LoadFpga, OverlayFails) {
    Board b;
    b.image("v0.94");
    auto e = loadError(b, "logic", [](const std::vector<std::string>&) { return CommandResult{1, "line 1\nfpgautil: failed\n"}; });
    EXPECT_EQ(e.code, Exit::Hw);
    EXPECT_NE(e.message.find("fpgautil: failed"), std::string::npos) << e.message;
    // exit 0 but the image did not change
    e = loadError(b, "logic", [](const std::vector<std::string>&) { return CommandResult{0, ""}; });
    EXPECT_EQ(e.code, Exit::Hw);
    EXPECT_EQ(e.details.at("loaded").asString(), "v0.94");
}

TEST(LoadFpga, RunCommand) {
    const auto r = runCommand({"/bin/sh", "-c", "echo out; echo err >&2; exit 3"});
    EXPECT_EQ(r.status, 3);
    EXPECT_EQ(r.output, "out\nerr\n");
    EXPECT_EQ(runCommand({"/nonexistent/x"}).status, 127);
}
