#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <thread>

#include "rp-cli/describe.h"
#include "rp-cli/files.h"
#include "rp-cli/lint.h"
#include "rp-cli/parse.h"
#include "rp-cli/testing.h"

namespace fs = std::filesystem;
namespace files = rp::cli::files;
using files::Format;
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

auto messageOf(const std::function<void()>& f) -> std::string {
    try {
        f();
    } catch (const rp::cli::CliError& e) {
        return e.error().message + " | " + e.error().remedy;
    }
    return {};
}

auto readFile(const std::string& path) -> std::string {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

auto shellSha(const std::string& path) -> std::string {
    std::string cmd = "sha256sum '" + path + "'";
    FILE* p = ::popen(cmd.c_str(), "r");
    char buf[128] = {};
    const size_t n = std::fread(buf, 1, 64, p);
    ::pclose(p);
    return std::string(buf, n);
}

class Dir : public ::testing::Test {
   protected:
    void SetUp() override {
        m_dir = fs::path(::testing::TempDir()) / ("rp_cli_files_" + std::to_string(::getpid()));
        fs::remove_all(m_dir);
        fs::create_directories(m_dir);
    }
    void TearDown() override { fs::remove_all(m_dir); }
    auto path(const std::string& name) const -> std::string { return (m_dir / name).string(); }
    auto leftovers() const -> std::vector<std::string> {
        std::vector<std::string> out;
        for (const auto& e : fs::directory_iterator(m_dir)) {
            if (e.path().filename().string().find(".part.") != std::string::npos) {
                out.push_back(e.path().string());
            }
        }
        return out;
    }
    static auto target(const std::string& p, bool force = false, Format f = Format::Bin) -> files::Target {
        files::Target t;
        t.path = p;
        t.force = force;
        t.format = f;
        t.sha256 = true;
        return t;
    }
    fs::path m_dir;
};

auto spec(std::vector<Format> formats = {Format::Bin, Format::Csv}) -> std::pair<rp::cli::ToolSpec, files::OutputDecl> {
    rp::cli::ToolSpec s("acq", "Acquire");
    auto d = files::addOutputOptions(s, std::move(formats));
    s.addStandardOptions();
    return {std::move(s), d};
}

auto parseArgs(const rp::cli::ToolSpec& s, std::vector<std::string> args) -> rp::cli::Values {
    args.insert(args.begin(), "acq");
    std::vector<char*> argv;
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    argv.push_back(nullptr);
    return rp::cli::parse(s, static_cast<int>(args.size()), argv.data());
}

}  // namespace

// ---- sha256

TEST(Sha256, NistVectors) {
    EXPECT_EQ(files::sha256Hex(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(files::sha256Hex("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    EXPECT_EQ(files::sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    files::Sha256 s;
    const std::string a(1000, 'a');
    for (int i = 0; i < 1000; ++i) {
        s.update(a.data(), a.size());
    }
    EXPECT_EQ(s.hex(), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") << "one million 'a'";
    EXPECT_EQ(s.hex(), files::sha256Hex("")) << "starts over after hex()";
}

TEST(Sha256, PiecesOfAnyLengthGiveTheSameDigest) {
    std::mt19937 rng(7);
    std::string data(100000, '\0');
    for (auto& c : data) {
        c = static_cast<char>(rng());
    }
    const auto whole = files::sha256Hex(data);
    for (int round = 0; round < 20; ++round) {
        files::Sha256 s;
        size_t pos = 0;
        while (pos < data.size()) {
            const size_t n = std::min<size_t>(data.size() - pos, rng() % 200);
            s.update(data.data() + pos, n);
            pos += n;
        }
        EXPECT_EQ(s.hex(), whole);
    }
}

// ---- options

TEST(OutputOptions, TableAndDescribe) {
    auto [s, d] = spec();
    EXPECT_TRUE(s.validate().empty()) << s.validate().front();
    EXPECT_TRUE(rp::cli::lintNames(s).empty()) << rp::cli::lintNames(s).front();
    const auto desc = rp::cli::describe(s);
    EXPECT_TRUE(rp::cli::testing::checkDescribe(desc).empty());
    EXPECT_EQ(s.findOption("out")->shortLetter(), 0) << "-o is --volt of acquire";
    EXPECT_EQ(codeOf([&] { parseArgs(s, {"--force"}); }), Exit::Param) << "--force needs --out";
    EXPECT_EQ(codeOf([&] { parseArgs(s, {"--sha256"}); }), Exit::Param) << "--sha256 needs --out";
}

TEST(OutputOptions, Target) {
    auto [s, d] = spec();
    EXPECT_FALSE(files::outputTarget(parseArgs(s, {}), d));
    auto t = files::outputTarget(parseArgs(s, {"--out", "x/../cap.CSV"}), d);
    ASSERT_TRUE(t);
    EXPECT_EQ(t->kind, files::Target::Kind::File);
    EXPECT_TRUE(fs::path(t->path).is_absolute());
    EXPECT_EQ(fs::path(t->path).filename(), "cap.CSV");
    EXPECT_EQ(t->format, Format::Csv) << "by the extension, any case";
    EXPECT_FALSE(t->sha256);
    EXPECT_TRUE(files::outputTarget(parseArgs(s, {"--out", "c.bin", "--sha256"}), d)->sha256);
    EXPECT_EQ(files::outputTarget(parseArgs(s, {"--out", "cap.dat"}), d)->format, Format::Bin) << "the first format";
    EXPECT_EQ(files::outputTarget(parseArgs(s, {"--out", "cap", "--format", "csv"}), d)->format, Format::Csv);
    EXPECT_EQ(codeOf([&] { files::outputTarget(parseArgs(s, {"--out", "cap.bin", "--format", "csv"}), d); }), Exit::Param);
    t = files::outputTarget(parseArgs(s, {"--out", "tcp://10.0.0.5:9000"}), d);
    ASSERT_TRUE(t);
    EXPECT_EQ(t->kind, files::Target::Kind::Tcp);
    EXPECT_EQ(t->host, "10.0.0.5");
    EXPECT_EQ(t->port, 9000);
    EXPECT_EQ(files::outputTarget(parseArgs(s, {"--out", "tcp://[::1]:9"}), d)->host, "::1");
    for (const char* bad : {"tcp://host", "tcp://:9000", "tcp://h:0", "tcp://h:70000", "tcp://h:9x"}) {
        EXPECT_EQ(codeOf([&] { files::outputTarget(parseArgs(s, {"--out", bad}), d); }), Exit::Param) << bad;
    }
    EXPECT_EQ(codeOf([&] { files::outputTarget(parseArgs(s, {"--out", "tcp://h:9", "--force"}), d); }), Exit::Param);
}

TEST(OutputOptions, BinFreqIsABinFile) {
    rp::cli::ToolSpec s("tool", "A tool.");
    const auto d = files::addOutputOptions(s, {Format::Csv, Format::Bin, Format::BinFreq});
    s.addStandardOptions();
    EXPECT_EQ(files::outputTarget(parseArgs(s, {"--out", "s.bin"}), d)->format, Format::Bin);
    EXPECT_EQ(files::outputTarget(parseArgs(s, {"--out", "s.bin", "--format", "bin_freq"}), d)->format, Format::BinFreq);
    EXPECT_EQ(files::outputTarget(parseArgs(s, {"--out", "s.dat", "--format", "bin_freq"}), d)->format, Format::BinFreq);
    EXPECT_EQ(codeOf([&] { files::outputTarget(parseArgs(s, {"--out", "s.csv", "--format", "bin_freq"}), d); }), Exit::Param);
}

// ---- files

TEST_F(Dir, TheFileAppearsOnlyAtCommit) {
    const auto p = path("cap.bin");
    auto sink = files::Sink::open(target(p), 10);
    sink->write("hello ", 6);
    EXPECT_FALSE(fs::exists(p));
    EXPECT_EQ(leftovers().size(), 1u);
    sink->write("world", 5);
    const auto info = sink->commit();
    EXPECT_EQ(readFile(p), "hello world");
    EXPECT_EQ(info.path, p);
    EXPECT_EQ(info.sizeBytes, 11u);
    EXPECT_EQ(info.sha256.value_or(""), files::sha256Hex("hello world"));
    EXPECT_EQ(info.sha256.value_or(""), shellSha(p));
    EXPECT_EQ(files::sha256File(p), info.sha256.value_or(""));
    EXPECT_TRUE(leftovers().empty());
    EXPECT_EQ(codeOf([&] { sink->write("x", 1); }), Exit::Internal);
}

TEST_F(Dir, NoHashWithoutTheOption) {
    auto t = target(path("cap.bin"));
    t.sha256 = false;
    auto sink = files::Sink::open(t, 10);
    sink->write("abc", 3);
    const auto info = sink->commit();
    EXPECT_FALSE(info.sha256);
    EXPECT_EQ(info.sizeBytes, 3u);
}

TEST_F(Dir, AnErrorOrAStopLeavesNothing) {
    const auto p = path("cap.bin");
    try {
        auto sink = files::Sink::open(target(p), 10);
        sink->write("data", 4);
        rp::cli::fail(Exit::Hw, "the capture failed");
    } catch (const rp::cli::CliError&) {
    }
    EXPECT_FALSE(fs::exists(p));
    EXPECT_TRUE(leftovers().empty());
    {
        auto sink = files::Sink::open(target(p), 10);
        rp::cli::detail::noteSignal(SIGINT);
        EXPECT_EQ(codeOf([&] { sink->write("data", 4); }), Exit::Interrupted);
        rp::cli::detail::resetSignal();
    }
    EXPECT_FALSE(fs::exists(p));
    EXPECT_TRUE(leftovers().empty());
}

TEST_F(Dir, TheSecondSignalRemovesTheTemporaryFile) {
    // the hard exit of run(): removeTempPaths() from the handler, then _exit
    const auto p = path("cap.bin");
    const pid_t child = ::fork();
    if (child == 0) {
        auto sink = files::Sink::open(target(p), 10);
        sink->write("data", 4);
        rp::cli::detail::removeTempPaths();
        ::_exit(130);
    }
    int status = 0;
    ::waitpid(child, &status, 0);
    EXPECT_EQ(WEXITSTATUS(status), 130);
    EXPECT_TRUE(leftovers().empty());
    EXPECT_FALSE(fs::exists(p));
}

TEST_F(Dir, AFileThatIsThereNeedsForce) {
    const auto p = path("cap.bin");
    std::ofstream(p) << "old";
    EXPECT_NE(messageOf([&] { files::Sink::open(target(p), 10); }).find("--force"), std::string::npos);
    EXPECT_EQ(codeOf([&] { files::Sink::open(target(p), 10); }), Exit::Param);
    EXPECT_EQ(readFile(p), "old");
    auto sink = files::Sink::open(target(p, true), 10);
    sink->write("new", 3);
    sink->commit();
    EXPECT_EQ(readFile(p), "new");
    EXPECT_TRUE(leftovers().empty());
}

TEST_F(Dir, AFileThatAppearsMeanwhileIsNotReplaced) {
    const auto p = path("cap.bin");
    auto sink = files::Sink::open(target(p), 10);
    sink->write("new", 3);
    std::ofstream(p) << "other";
    EXPECT_EQ(codeOf([&] { sink->commit(); }), Exit::Param);
    EXPECT_EQ(readFile(p), "other");
    sink.reset();
    EXPECT_TRUE(leftovers().empty());
}

TEST_F(Dir, WrongPlaces) {
    EXPECT_EQ(codeOf([&] { files::Sink::open(target(path("no/such/dir/cap.bin")), 10); }), Exit::Param);
    fs::create_directories(path("sub"));
    EXPECT_EQ(codeOf([&] { files::Sink::open(target(path("sub"), true), 10); }), Exit::Param) << "a directory, even with --force";
    EXPECT_EQ(codeOf([&] { files::Sink::open(target("/dev/null", true), 10); }), Exit::Param) << "not a regular file";
    if (::geteuid() != 0) {
        fs::permissions(path("sub"), fs::perms::owner_read | fs::perms::owner_exec);
        EXPECT_EQ(codeOf([&] { files::Sink::open(target(path("sub/cap.bin")), 10); }), Exit::Io);
        fs::permissions(path("sub"), fs::perms::owner_all);
    }
}

TEST_F(Dir, NotEnoughSpaceBeforeTheStart) {
    const auto msg = messageOf([&] { files::Sink::open(target(path("cap.bin")), uint64_t(1) << 60); });
    EXPECT_NE(msg.find("not enough space"), std::string::npos) << msg;
    EXPECT_NE(msg.find("EiB") == std::string::npos ? msg.find("GiB") : 0, std::string::npos) << msg;
    EXPECT_EQ(codeOf([&] { files::Sink::open(target(path("cap.bin")), uint64_t(1) << 60); }), Exit::Io);
    EXPECT_TRUE(leftovers().empty());
}

TEST_F(Dir, TheDiskFillsDuringTheWrite) {
    // RLIMIT_FSIZE stands for a full disk: write() fails with EFBIG once the file reaches it
    const auto p = path("cap.bin");
    const pid_t child = ::fork();
    if (child == 0) {
        std::signal(SIGXFSZ, SIG_IGN);
        rlimit lim{4096, 4096};
        ::setrlimit(RLIMIT_FSIZE, &lim);
        Exit code = Exit::Ok;
        {
            auto sink = files::Sink::open(target(p), 100);
            std::vector<char> block(1000, 'x');
            code = codeOf([&] {
                for (int i = 0; i < 10; ++i) {
                    sink->write(block.data(), block.size());
                }
            });
        }
        ::_exit(static_cast<int>(code));
    }
    int status = 0;
    ::waitpid(child, &status, 0);
    EXPECT_EQ(WEXITSTATUS(status), static_cast<int>(Exit::Io));
    EXPECT_FALSE(fs::exists(p));
    EXPECT_TRUE(leftovers().empty());
}

// ---- BIN and CSV

TEST_F(Dir, BinIsTheStreamFile) {
    const auto p = path("cap.bin");
    bin_lib::FileInfo info;
    info.clock = 125000000;
    info.decimation = 8;
    info.startTime = 1764570000000000000;
    info.channels = {{1, bin_lib::SampleType::INT16, bin_lib::CHANNEL_FLAG_SCALE, 14, bin_lib::InputGain::LV, 1.0f / 8192, 0.0f},
                     {2, bin_lib::SampleType::INT16, bin_lib::CHANNEL_FLAG_SCALE, 14, bin_lib::InputGain::HV, 20.0f / 8192, 0.01f}};
    std::vector<int16_t> a(1000), b(1000);
    for (int i = 0; i < 1000; ++i) {
        a[i] = static_cast<int16_t>(i);
        b[i] = static_cast<int16_t>(-i);
    }
    auto sink = files::Sink::open(target(p), 10000);
    {
        files::BinWriter w(*sink, info, 512);  // small blocks: 256 samples each
        w.append(0, a.data(), a.size(), 0, 3);
        w.append(1, b.data(), b.size());
    }
    const auto f = sink->commit();
    EXPECT_EQ(f.sha256.value_or(""), shellSha(p));
    bin_lib::FileReader r;
    ASSERT_TRUE(r.open(p)) << r.error();
    EXPECT_EQ(r.info().decimation, 8u);
    EXPECT_EQ(r.info().channels[1].gain, bin_lib::InputGain::HV);
    EXPECT_FLOAT_EQ(r.info().channels[1].offsetV, 0.01f);
    EXPECT_EQ(r.samples(0, false), 1000u);
    std::vector<int16_t> back(1000);
    EXPECT_EQ(r.read(1, 0, 1000, back.data(), false), 1000u);
    EXPECT_EQ(back, b);
    bin_lib::BlockInfo blk;
    std::vector<uint8_t> data;
    r.rewind();
    int blocks = 0;
    while (r.nextBlock(blk, data)) {
        ++blocks;
    }
    EXPECT_EQ(blocks, 8) << "1000 samples in blocks of 256";
}

TEST_F(Dir, CsvHeadAndNumbers) {
    const auto p = path("cap.csv");
    auto sink = files::Sink::open(target(p, false, Format::Csv), 100);
    {
        files::CsvWriter w(*sink, {{"time", "s"}, {"ch1", "V"}, {"index", ""}});
        w.row({-8e-9, 0.123456789012, 0});
        w.row({0, -1.5, 1});
        w.flush();
    }
    sink->commit();
    EXPECT_EQ(readFile(p), "time_s,ch1_v,index\n-8e-09,0.123456789,0\n0,-1.5,1\n");
    EXPECT_EQ(files::csvColumnName("rate", "Hz"), "rate_hz");
    EXPECT_EQ(files::csvColumnName("n", "furlong"), "n_furlong");
}

TEST_F(Dir, CsvManyRows) {
    const auto p = path("big.csv");
    auto sink = files::Sink::open(target(p, false, Format::Csv), 1 << 20);
    {
        files::CsvWriter w(*sink, {{"i", ""}});
        for (int i = 0; i < 100000; ++i) {
            w.row({static_cast<double>(i)});
        }
        w.flush();
        EXPECT_EQ(codeOf([&] { w.row({1, 2}); }), Exit::Internal);
    }
    const auto f = sink->commit();
    EXPECT_EQ(f.sizeBytes, fs::file_size(p));
    EXPECT_EQ(f.sha256.value_or(""), shellSha(p));
}

// ---- TCP

TEST(TcpSink, SendsAllAndWaitsForTheReceiver) {
    const int ls = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ASSERT_EQ(::bind(ls, reinterpret_cast<sockaddr*>(&a), sizeof(a)), 0);
    socklen_t len = sizeof(a);
    ::getsockname(ls, reinterpret_cast<sockaddr*>(&a), &len);
    ::listen(ls, 1);
    std::string got;
    std::thread rx([&] {
        const int c = ::accept(ls, nullptr, nullptr);
        char buf[65536];
        ssize_t n;
        while ((n = ::recv(c, buf, sizeof(buf), 0)) > 0) {
            got.append(buf, static_cast<size_t>(n));
        }
        ::close(c);
    });
    files::Target t;
    t.kind = files::Target::Kind::Tcp;
    t.host = "127.0.0.1";
    t.port = ntohs(a.sin_port);
    t.path = "tcp://127.0.0.1:" + std::to_string(t.port);
    t.sha256 = true;
    std::string data(3 << 20, '\0');
    for (size_t i = 0; i < data.size(); ++i) {
        data[i] = static_cast<char>(i * 7);
    }
    auto sink = files::Sink::open(t, 0);
    for (size_t pos = 0; pos < data.size(); pos += 100000) {
        sink->write(data.data() + pos, std::min<size_t>(100000, data.size() - pos));
    }
    const auto f = sink->commit();
    rx.join();
    ::close(ls);
    EXPECT_EQ(got.size(), data.size());
    EXPECT_TRUE(got == data);
    EXPECT_EQ(f.sha256.value_or(""), files::sha256Hex(data));
    EXPECT_EQ(f.path, t.path);
}

TEST(TcpSink, NobodyListens) {
    // a port that was just free: connection refused
    const int s = ::socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a));
    socklen_t len = sizeof(a);
    ::getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
    ::close(s);
    files::Target t;
    t.kind = files::Target::Kind::Tcp;
    t.host = "127.0.0.1";
    t.port = ntohs(a.sin_port);
    t.path = "tcp://127.0.0.1:" + std::to_string(t.port);
    const auto msg = messageOf([&] { files::Sink::open(t, 0, std::chrono::milliseconds(500)); });
    EXPECT_NE(msg.find("cannot connect"), std::string::npos) << msg;
    EXPECT_NE(msg.find("start the receiver"), std::string::npos) << msg;
}

// ---- the result

TEST(FileList, FilesInTheResult) {
    auto [s, d] = spec();
    const auto dir = fs::path(::testing::TempDir()) / ("rp_cli_files_run_" + std::to_string(::getpid()));
    fs::create_directories(dir);
    const auto p = (dir / "cap.csv").string();
    const rp::cli::SpecBody body = [&](const rp::cli::Values& v, rp::cli::Output& out) {
        files::FileList list(out, d);
        if (const auto t = files::outputTarget(v, d)) {
            auto sink = files::Sink::open(*t, 100);
            files::CsvWriter w(*sink, {{"v", "V"}});
            w.row({1});
            w.flush();
            list.add(sink->commit());
        }
        return 0;
    };
    auto r = rp::cli::testing::runInProcess(s, {"--json"}, body);
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"files\":[]"), std::string::npos) << r.out;
    r = rp::cli::testing::runInProcess(s, {"--json", "--out", p}, body);
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find("\"format\":\"csv\""), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"size_bytes\":6"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("\"sha256\":null"), std::string::npos) << r.out;
    fs::remove(p);
    r = rp::cli::testing::runInProcess(s, {"--json", "--out", p, "--sha256"}, body);
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_NE(r.out.find(files::sha256Hex("v_v\n1\n")), std::string::npos) << r.out;
    r = rp::cli::testing::runInProcess(s, {"--json", "--out", p}, body);
    EXPECT_EQ(r.exitCode, 2) << "exists";
    EXPECT_NE(r.out.find("--force"), std::string::npos) << r.out;
    fs::remove_all(dir);
}
