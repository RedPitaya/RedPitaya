// rp-la on the build host: the option table, RLE, the decoders' keys, and the body against a fake
// logic analyzer and a board as a directory tree.

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "decoders.h"
#include "la_body.h"
#include "la_hw.h"
#include "la_spec.h"
#include "rle.h"
#include "rp-cli/describe.h"
#include "rp-cli/error.h"
#include "rp-cli/lint.h"
#include "rp-cli/testing.h"

namespace fs = std::filesystem;
namespace board = rp::cli::board;
using namespace latool;

namespace {

// words: (count - 1, value) pairs
auto words(std::initializer_list<std::pair<int, int>> runs) -> std::vector<uint8_t> {
    std::vector<uint8_t> w;
    for (const auto& [count, value] : runs) {
        int left = count;
        while (left > 0) {
            const int n = std::min(left, 256);
            w.push_back(static_cast<uint8_t>(n - 1));
            w.push_back(static_cast<uint8_t>(value));
            left -= n;
        }
    }
    return w;
}

// DIN0 a square of `period` samples (half high), DIN1 high all the time, for `samples` samples.
auto square(int period, int samples) -> std::vector<uint8_t> {
    std::vector<uint8_t> w;
    for (int s = 0; s < samples; s += period / 2) {
        const int high = (s / (period / 2)) % 2;
        w.push_back(static_cast<uint8_t>(period / 2 - 1));
        w.push_back(static_cast<uint8_t>(0x02 | high));
    }
    return w;
}

class FakeLa final : public LaHw {
   public:
    std::vector<std::string> calls;
    std::vector<uint8_t> capture = square(10, 2000);
    bool fires = true;  // the trigger condition holds at once
    std::vector<Packet> packets;
    int openRc = 0;
    std::array<Edge, kLines> triggers{};
    uint32_t pre = 0, post = 0, dec = 0;

    auto open() -> int override { return log("open()"), openRc; }
    auto close() -> int override { return log("close()"), 0; }
    auto enableRle(bool e) -> int override { return log(std::string("enableRle(") + (e ? "1" : "0") + ")"), 0; }
    auto setPolarity(uint32_t m) -> int override { return log("setPolarity(" + std::to_string(m) + ")"), 0; }
    auto setTriggers(const std::array<Edge, kLines>& t) -> int override {
        triggers = t;
        return log("setTriggers()"), 0;
    }
    auto run(uint32_t pr, uint32_t po, uint32_t d) -> int override {
        pre = pr, post = po, dec = d;
        std::lock_guard lock(m_mutex);
        m_running = true;
        m_triggered = fires;
        return log("run(" + std::to_string(pr) + "," + std::to_string(po) + "," + std::to_string(d) + ")"), 0;
    }
    auto waitData() -> int override {
        std::unique_lock lock(m_mutex);
        m_cv.wait(lock, [this] { return m_triggered; });
        m_running = false;
        return 0;
    }
    auto softwareTrigger() -> int override {
        log("softwareTrigger()");
        std::lock_guard lock(m_mutex);
        if (m_running) {
            m_triggered = true;
            m_cv.notify_all();
        }
        return 0;
    }
    auto capturedWords(uint32_t& w) -> int override {
        w = static_cast<uint32_t>(capture.size() / 2);
        return 0;
    }
    auto readWords(uint8_t* buffer, size_t bytes, uint32_t& w, uint64_t& samples) -> int override {
        if (bytes < capture.size()) {
            return 5;
        }
        std::copy(capture.begin(), capture.end(), buffer);
        w = static_cast<uint32_t>(capture.size() / 2);
        samples = samplesOf(capture.data(), capture.size());
        return log("readWords()"), 0;
    }
    auto ringBytes() -> uint64_t override { return 32u << 20; }
    auto usableMemory() -> uint64_t override { return 200u << 20; }
    auto decode(const DecoderSpec& spec, const uint8_t*, size_t) -> std::vector<Packet> override {
        log("decode(" + spec.name + "," + spec.libJson + ")");
        return packets;
    }
    auto annotation(DecoderType, uint8_t control) -> std::string override { return control == 0 ? "Parity error" : "Data"; }

    auto index(const std::string& call) const -> int {
        for (size_t i = 0; i < calls.size(); ++i) {
            if (calls[i].rfind(call, 0) == 0) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

   private:
    auto log(const std::string& s) -> void {
        std::lock_guard lock(m_log);
        calls.push_back(s);
    }
    std::mutex m_log;
    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_running = false;
    bool m_triggered = false;
};

// A board as a directory tree: the image, the ports, the images there are.
class Tree {
   public:
    Tree() : m_root(fs::path(::testing::TempDir()) / ("rp_la_" + std::to_string(::getpid()) + "_" + std::to_string(++s_count))) {
        fs::remove_all(m_root);
        for (const char* image : {"v0.94", "logic"}) {
            write("opt/redpitaya/fpga/z10_125/" + std::string(image) + "/fpga.bin", "");
        }
        write("proc/net/tcp", "  sl  local_address rem_address   st\n");
        write("proc/net/tcp6", "  sl  local_address rem_address   st\n");
        image("logic");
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

   private:
    static inline int s_count = 0;
    fs::path m_root;
};

auto facts() -> board::BoardFacts {
    board::BoardFacts f;
    f.modelId = 2;
    f.modelName = "STEMlab 125-14 v1.1";
    f.baseRateHz = 125000000;
    f.adcRateHz = 125000000;
    f.adcChannels = 2;
    f.gpioP = 8;
    f.gpioN = 8;
    return f;
}

auto runLa(FakeLa& hw, const Tree& tree, const std::vector<std::string>& args, board::CommandRunner runner = nullptr) -> rp::cli::testing::RunResult {
    const auto ctx = board::Context::fromFacts(facts());
    const La la = makeLa(ctx);
    Env env;
    env.root = tree.root();
    if (runner) {
        env.runCommand = runner;
    }
    return rp::cli::testing::runInProcess(la.spec, args, [&](const rp::cli::Values& v, rp::cli::Output& out) { return latool::run(la, ctx, v, out, hw, env); });
}

auto number(const std::string& out, const std::string& key) -> double {
    const auto p = out.find("\"" + key + "\":");
    return p == std::string::npos ? NAN : std::strtod(out.c_str() + p + key.size() + 3, nullptr);
}

auto readFile(const std::string& path) -> std::string {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

}  // namespace

// ---- the table

TEST(LaSpec, DescribeAndNames) {
    const La la = makeLa(board::Context::fromFacts(facts()));
    EXPECT_TRUE(rp::cli::testing::checkDescribe(rp::cli::describe(la.spec)).empty());
    const auto names = rp::cli::lintNames(la.spec);
    EXPECT_TRUE(names.empty()) << names.front();
    const auto examples = rp::cli::checkExamples(la.spec);
    EXPECT_TRUE(examples.empty()) << examples.front();
}

// ---- RLE

TEST(Rle, Lines) {
    EXPECT_EQ(lineIndex("DIN3"), 3);
    EXPECT_EQ(lineIndex("dio7_p"), 7);
    EXPECT_FALSE(lineIndex("DIN8"));
    EXPECT_FALSE(lineIndex("DIO0_N"));
}

TEST(Rle, SummaryOfASquare) {
    const auto w = square(10, 2000);
    const auto s = summarize(w.data(), w.size());
    EXPECT_EQ(s.samples, 2000u);
    const auto& d0 = s.lines[0];
    EXPECT_EQ(d0.first, 0);
    EXPECT_EQ(d0.last, 1);
    EXPECT_EQ(d0.rising, 200u);
    EXPECT_EQ(d0.falling, 199u);
    EXPECT_EQ(d0.firstEdge.value_or(0), 5u);
    EXPECT_NEAR(*d0.periodSamples(), 10.0, 1e-9);
    EXPECT_EQ(d0.highSamples, 1000u);
    EXPECT_EQ(s.lines[1].first, 1);
    EXPECT_EQ(s.lines[1].rising, 0u);
    EXPECT_EQ(s.lines[1].highSamples, 2000u);
    EXPECT_FALSE(s.lines[1].periodSamples());
}

TEST(Rle, LongRunsAndChanges) {
    const auto w = words({{1000, 0}, {3, 1}, {600, 0}});  // 1000 = 3 words of 256 + 1 of 232
    EXPECT_EQ(samplesOf(w.data(), w.size()), 1603u);
    std::vector<std::pair<uint64_t, int>> changes;
    forEachChange(w.data(), w.size(), [&](uint64_t s, uint8_t v) { changes.emplace_back(s, v); });
    ASSERT_EQ(changes.size(), 3u) << "words of the same value are one stretch";
    EXPECT_EQ(changes[1], std::make_pair(uint64_t(1000), 1));
    EXPECT_EQ(changes[2], std::make_pair(uint64_t(1003), 0));
}

TEST(Rle, VcdAndCsv) {
    const auto w = words({{4, 0}, {2, 1}, {4, 0}});
    std::string vcd;
    writeVcd(w.data(), w.size(), 125e6, 4, "test", [&](const std::string& s) { vcd += s; });
    EXPECT_NE(vcd.find("$timescale 1ps $end"), std::string::npos);
    EXPECT_NE(vcd.find("$var wire 1 ! DIN0 $end"), std::string::npos);
    EXPECT_NE(vcd.find("#0\n$dumpvars\n0!"), std::string::npos) << vcd;
    EXPECT_NE(vcd.find("#32000\n1!\n1)"), std::string::npos) << "DIN0 and the trigger marker at sample 4 (32 ns)\n" << vcd;
    EXPECT_NE(vcd.find("#48000\n0!"), std::string::npos) << vcd;
    EXPECT_NE(vcd.find("#80000\n"), std::string::npos) << "the end of the capture";
    std::string csv;
    writeChangesCsv(w.data(), w.size(), 125e6, 4, [&](const std::string& s) { csv += s; });
    EXPECT_EQ(csv,
              "time_s,sample,din0,din1,din2,din3,din4,din5,din6,din7\n"
              "-3.2e-08,0,0,0,0,0,0,0,0,0\n"
              "0,4,1,0,0,0,0,0,0,0\n"
              "1.6e-08,6,0,0,0,0,0,0,0,0\n");
}

TEST(Rle, VcdTriggerBetweenChanges) {
    const auto w = words({{10, 0}, {10, 1}});
    std::string vcd;
    writeVcd(w.data(), w.size(), 125e6, 5, "t", [&](const std::string& s) { vcd += s; });
    EXPECT_NE(vcd.find("#40000\n1)"), std::string::npos) << vcd;
    EXPECT_LT(vcd.find("#40000"), vcd.find("#80000")) << "times in order";
}

// ---- decoders

TEST(Decoders, UartSettings) {
    const auto d = parseDecoder("uart:rx=DIN0,baud=115200,parity=even,stop=1.5,bits=7", 25e6);
    EXPECT_EQ(d.type, DecoderType::Uart);
    EXPECT_EQ(d.libJson,
              "{\"rx\":\"DIN0\",\"tx\":\"None\",\"baudrate\":115200,\"num_data_bits\":\"Bits7\",\"parity\":\"Even\",\"num_stop_bits\":\"Stop_Bit_15\","
              "\"bitOrder\":\"LsbFirst\",\"invert\":\"No\",\"acq_speed\":25000000}");
    EXPECT_EQ(d.lines, std::set<int>{0});
    EXPECT_EQ(d.errorAnnotations.count(0), 1u);
}

TEST(Decoders, SpiI2cCan) {
    EXPECT_NE(parseDecoder("spi:clk=DIO0_P,mosi=DIN1,cs=DIN3,cpha=1,bits=16", 125e6).libJson.find("\"cs\":\"DIN3\",\"cpol\":0,\"cpha\":1,\"word_size\":16"), std::string::npos);
    EXPECT_NE(parseDecoder("i2c:scl=DIN0,sda=DIN1,address=unshifted", 125e6).libJson.find("\"address_format\":\"Unshifted\""), std::string::npos);
    EXPECT_NE(parseDecoder("can:rx=DIN2,bitrate=500000,sample_point=75", 125e6).libJson.find("\"nominal_bitrate\":500000,\"fast_bitrate\":2000000,\"sample_point\":75"),
              std::string::npos);
}

TEST(Decoders, Errors) {
    const auto code = [](const std::string& text) {
        try {
            parseDecoder(text, 125e6);
        } catch (const rp::cli::CliError& e) {
            return std::make_pair(static_cast<int>(e.error().code), e.error().message + " / " + e.error().remedy);
        }
        return std::make_pair(0, std::string());
    };
    EXPECT_EQ(code("usb:rx=DIN0").first, 2);
    EXPECT_NE(code("usb:rx=DIN0").second.find("uart, spi, i2c, can"), std::string::npos);
    EXPECT_NE(code("uart:rx=DIN0,speed=9600").second.find("baud"), std::string::npos) << "names the keys";
    EXPECT_NE(code("uart:rx=DIN9").second.find("not a line"), std::string::npos);
    EXPECT_NE(code("uart:rx=DIN0,tx=DIN0").second.find("both DIN0"), std::string::npos);
    EXPECT_NE(code("uart:baud=9600").second.find("needs rx or tx"), std::string::npos);
    EXPECT_NE(code("spi:clk=DIN0").second.find("needs mosi or miso"), std::string::npos);
    EXPECT_NE(code("uart:rx=DIN0,baud=0").second.find("1..1e+08"), std::string::npos);
    EXPECT_NE(code("uart:rx=DIN0,baud=9600.5").second.find("whole"), std::string::npos);
    EXPECT_NE(code("uart:rx=DIN0,parity=mark").second.find("none, even, odd, zero, one"), std::string::npos);
    EXPECT_NE(code("uart:rx=DIN0,rx=DIN1").second.find("twice"), std::string::npos);
    EXPECT_NE(code("uart:rx").second.find("no value"), std::string::npos);
}

// ---- the body

TEST(LaBody, CaptureNow) {
    Tree t;
    FakeLa hw;
    hw.fires = false;  // only the software trigger ends it
    const auto r = runLa(hw, t, {"--post", "1500", "--pre", "500", "--rate", "25M", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(hw.dec, 5u);
    EXPECT_EQ(hw.pre, 500u);
    EXPECT_EQ(hw.post, 1500u);
    EXPECT_LT(hw.index("open()"), hw.index("enableRle(1)")) << "the open resets RLE";
    EXPECT_LT(hw.index("enableRle(1)"), hw.index("run("));
    EXPECT_GT(hw.index("softwareTrigger()"), hw.index("run("));
    EXPECT_EQ(hw.calls.back(), "close()");
    EXPECT_NE(r.out.find("\"triggered_by\":\"software\""), std::string::npos);
    EXPECT_EQ(number(r.out, "trigger_index"), 501) << "2000 samples, 1500 from the trigger on: the FPGA keeps pre + 1 before it";
    EXPECT_EQ(number(r.out, "rate_hz"), 25e6);
    // DIN0: 10 samples per period at 25 MHz
    EXPECT_NEAR(number(r.out, "frequency_hz"), 2.5e6, 1) << r.out;
    EXPECT_NE(r.out.find("\"decoders\":[]"), std::string::npos);
}

TEST(LaBody, RateSnapsWithAWarning) {
    Tree t;
    FakeLa hw;
    const auto r = runLa(hw, t, {"--rate", "30M", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(hw.dec, 4u) << "125 MHz / 30 MHz = 4.17";
    EXPECT_NE(r.out.find("not the FPGA clock / a whole decimation"), std::string::npos);
}

TEST(LaBody, TriggerSettings) {
    Tree t;
    FakeLa hw;
    const auto r = runLa(hw, t, {"--trigger", "DIN1=falling", "--trigger", "DIN2=low", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(hw.triggers[1], Edge::Falling);
    EXPECT_EQ(hw.triggers[2], Edge::Low);
    EXPECT_EQ(hw.triggers[0], Edge::None);
    EXPECT_EQ(hw.index("softwareTrigger()"), -1) << "the condition fired";
    EXPECT_NE(r.out.find("\"trigger\":\"DIN1=falling,DIN2=low\""), std::string::npos);
    EXPECT_NE(r.out.find("\"triggered_by\":\"trigger\""), std::string::npos);
}

TEST(LaBody, TwoEdgesBeforeTheBoard) {
    Tree t;
    FakeLa hw;
    const auto r = runLa(hw, t, {"--trigger", "DIN1=rising", "--trigger", "DIN2=falling", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
    EXPECT_NE(r.out.find("Only one line can trigger on an edge: DIN1 and DIN2"), std::string::npos);
    EXPECT_TRUE(hw.calls.empty());
    EXPECT_EQ(runLa(hw, t, {"--trigger", "DIN1=up", "--json"}).exitCode, 2);
    EXPECT_EQ(runLa(hw, t, {"--trigger", "DIN1=high", "--trigger", "DIN1=low", "--json"}).exitCode, 2);
    EXPECT_TRUE(hw.calls.empty());
}

TEST(LaBody, TimeoutEndsTheCapture) {
    Tree t;
    FakeLa hw;
    hw.fires = false;
    const auto r = runLa(hw, t, {"--trigger", "DIN0=rising", "--post", "1000", "--timeout", "50ms", "--json"});
    EXPECT_EQ(r.exitCode, 5) << r.out;
    EXPECT_NE(r.out.find("No trigger (DIN0=rising) in 0.05 s"), std::string::npos) << r.out;
    EXPECT_GT(hw.index("softwareTrigger()"), hw.index("run(")) << "the cleanup ends the capture";
    EXPECT_EQ(hw.calls.back(), "close()");
    EXPECT_EQ(hw.index("readWords()"), -1);
}

TEST(LaBody, NeedsTheLogicImage) {
    Tree t;
    t.image("v0.94");
    FakeLa hw;
    auto r = runLa(hw, t, {"--json"});
    EXPECT_EQ(r.exitCode, 4) << r.out;
    EXPECT_NE(r.out.find("--load-fpga"), std::string::npos) << "the remedy names the option";
    EXPECT_TRUE(hw.calls.empty());
    std::vector<std::string> ran;
    r = runLa(hw, t, {"--load-fpga", "--json"}, [&](const std::vector<std::string>& argv) {
        ran = argv;
        t.image("logic");
        return board::CommandResult{0, ""};
    });
    ASSERT_EQ(r.exitCode, 0) << r.out;
    ASSERT_EQ(ran.size(), 2u);
    EXPECT_EQ(ran[1], "logic");
    EXPECT_NE(r.out.find("\"replaced_image\":\"v0.94\""), std::string::npos);
    // restore
    r = runLa(hw, t, {"--restore-fpga", "--json"}, [&](const std::vector<std::string>& argv) {
        ran = argv;
        t.image("v0.94");
        return board::CommandResult{0, ""};
    });
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(ran[1], "v0.94");
    EXPECT_NE(r.out.find("\"replaced_image\":\"logic\""), std::string::npos);
}

TEST(LaBody, OpenFailsWithARemedy) {
    Tree t;
    FakeLa hw;
    hw.openRc = 1;
    const auto r = runLa(hw, t, {"--json"});
    EXPECT_EQ(r.exitCode, 6) << r.out;
    EXPECT_NE(r.out.find("same build"), std::string::npos);
}

TEST(LaBody, FilesAndDecoders) {
    Tree t;
    FakeLa hw;
    hw.packets = {Packet{"rx", 3, 0x41, 8, 600, 80}, Packet{"rx", 0, 0, 1, 700, 8}};
    const std::string vcd = t.path("cap.vcd");
    const std::string dec = t.path("uart.csv");
    const auto r = runLa(hw, t, {"--pre", "500", "--post", "1500", "--decode", "uart:rx=DIN0,baud=1000000", "--out", vcd, "--decoded-out", dec, "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(readFile(vcd).find("$enddefinitions"), std::string::npos);
    EXPECT_EQ(readFile(dec),
              "decoder,line,time_s,duration_s,annotation,value,bits,error\n"
              "uart,rx,7.92e-07,6.4e-07,Data,65,8,0\n"
              "uart,rx,1.592e-06,6.4e-08,Parity error,0,1,1\n");
    EXPECT_EQ(number(r.out, "packets"), 2);
    EXPECT_EQ(number(r.out, "errors"), 1);
    ASSERT_GE(hw.index("decode(uart,"), 0);
    EXPECT_NE(hw.calls[hw.index("decode(uart,")].find("\"acq_speed\":125000000"), std::string::npos) << "the decoder gets the sample rate";
    EXPECT_NE(r.out.find("\"format\":\"vcd\""), std::string::npos);
    EXPECT_NE(r.out.find("\"format\":\"csv\""), std::string::npos);
}

TEST(LaBody, DecodeFileWithoutTheBoard) {
    Tree t;
    t.image("v0.94");  // no image needed
    FakeLa hw;
    hw.packets = {Packet{"mosi", 0, 0xA5, 8, 10, 16}};
    const std::string in = t.path("cap.rle");
    const auto w = square(10, 200);
    std::ofstream(in, std::ios::binary).write(reinterpret_cast<const char*>(w.data()), static_cast<std::streamsize>(w.size()));
    auto r = runLa(hw, t, {"--decode-file", "--in", in, "--rate", "125M", "--decode", "spi:clk=DIN0,mosi=DIN1", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(number(r.out, "samples"), 200);
    EXPECT_EQ(number(r.out, "value"), 0xA5);
    EXPECT_EQ(hw.index("open()"), -1);
    EXPECT_EQ(runLa(hw, t, {"--decode-file", "--in", in, "--decode", "spi:clk=DIN0,mosi=DIN1", "--json"}).exitCode, 2) << "needs --rate";
    EXPECT_EQ(runLa(hw, t, {"--decode-file", "--in", in, "--rate", "125M", "--json"}).exitCode, 2) << "needs --decode";
    EXPECT_EQ(runLa(hw, t, {"--decode-file", "--in", in, "--rate", "125M", "--decode", "spi:clk=DIN0,mosi=DIN1", "--trigger", "DIN0=high", "--json"}).exitCode, 2);
    t.write("odd.rle", "abc");
    EXPECT_EQ(runLa(hw, t, {"--decode-file", "--in", t.path("odd.rle"), "--rate", "125M", "--decode", "spi:clk=DIN0,mosi=DIN1", "--json"}).exitCode, 2);
}

TEST(LaBody, Status) {
    Tree t;
    FakeLa hw;
    auto r = runLa(hw, t, {"--status", "--json"});
    ASSERT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"ready\":true"), std::string::npos) << r.out;
    t.image("v0.94");
    r = runLa(hw, t, {"--status", "--json"});
    EXPECT_NE(r.out.find("\"ready\":false"), std::string::npos);
    EXPECT_NE(r.out.find("\"logic_image\":false"), std::string::npos);
    EXPECT_TRUE(hw.calls.empty()) << "status reads files only";
}
