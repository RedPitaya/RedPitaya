#include <gtest/gtest.h>
#include <getopt.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "cli.h"
#include "options.h"
#include "rp-cli/describe.h"
#include "rp-cli/lint.h"
#include "rp-cli/testing.h"
#include "updater_spec.h"

namespace fs = std::filesystem;
using rp::cli::testing::RunResult;
using rp::cli::testing::runInProcess;

namespace {

auto has(const std::string& text, const std::string& part) -> bool {
    return text.find(part) != std::string::npos;
}

// The updater library without the network or the board.
class FakeBackend : public updater::Backend {
   public:
    auto localFiles() -> std::vector<updater::LocalFile> override { return local; }
    auto nightlyBuilds(std::vector<std::string>& files) -> bool override {
        ++serverCalls;
        files = nightly;
        return serverOk;
    }
    auto productionBuilds(const std::string& u, const std::string& p, std::vector<std::string>& files) -> bool override {
        ++serverCalls;
        user = u;
        password = p;
        files = production;
        return serverOk;
    }
    auto credentials() -> std::vector<std::string> override { return cred; }
    auto md5(const std::string& path, std::string& hash) -> bool override {
        if (path == "/missing") {
            return false;
        }
        hash = "md5-of-" + path;
        return true;
    }
    auto download(const std::string& url, const std::string& u, const std::string& p) -> bool override {
        downloads.push_back(url);
        user = u;
        password = p;
        if (downloadOk) {
            downloaded.insert(url.substr(url.rfind('/') + 1));
        }
        return downloadOk;
    }
    auto isValid(const std::string& name) -> bool override { return downloaded.count(name) != 0; }
    auto sizeOf(const std::string& name) -> std::optional<uint64_t> override { return downloaded.count(name) ? std::optional<uint64_t>(1000) : std::nullopt; }
    auto install(const std::string& name) -> int override {
        installed.push_back(name);
        return installCode;
    }

    std::vector<updater::LocalFile> local;
    std::vector<std::string> nightly;
    std::vector<std::string> production;
    std::vector<std::string> cred;
    bool serverOk = true;
    bool downloadOk = true;
    int installCode = 0;
    std::set<std::string> downloaded;
    std::vector<std::string> downloads, installed;
    int serverCalls = 0;
    std::string user, password;
};

// argv for the old parser and the router: argv[0] + args, nullptr at the end.
class Argv {
   public:
    explicit Argv(const std::vector<std::string>& args) : m_words{"updater"} {
        m_words.insert(m_words.end(), args.begin(), args.end());
        for (auto& w : m_words) {
            m_ptrs.push_back(w.data());
        }
        m_ptrs.push_back(nullptr);
    }
    auto argc() -> int { return static_cast<int>(m_words.size()); }
    auto argv() -> char** { return m_ptrs.data(); }

   private:
    std::vector<std::string> m_words;
    std::vector<char*> m_ptrs;
};

// The old getopt parser of options.cpp, from the start every time.
auto oldParse(const std::vector<std::string>& args) -> Options {
    Argv a(args);
    optind = 0;  // glibc: full reinitialization of getopt
    opterr = 0;
    auto o = parse(a.argc(), a.argv());
    opterr = 1;
    return o;
}

class UpdaterTool : public ::testing::Test {
   protected:
    void SetUp() override {
        m_root = (fs::path(::testing::TempDir()) / ("updater_" + std::to_string(::getpid()) + "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name())).string();
        fs::remove_all(m_root);
        fs::create_directories(m_root);
        backend.local = {
            {"ecosystem-2.07-901-1a2b3c4d5.zip", true, 123456789},
            {"ecosystem-2.07-902-abcdef012.zip", false, std::nullopt},
        };
        backend.nightly = {"ecosystem-2.07-900-0000000aa.zip", "ecosystem-2.07-903-0000000bb.zip"};
        backend.production = {"ecosystem-2.05-12-0123456ab_9876543cd.zip"};
    }
    void TearDown() override { fs::remove_all(m_root); }

    auto run(const std::vector<std::string>& args) -> RunResult {
        const auto u = updater::makeUpdater();
        return runInProcess(u.spec, args, body(u));
    }
    auto body(const updater::Updater& u) -> rp::cli::SpecBody {
        return [this, &u](const rp::cli::Values& v, rp::cli::Output& out) {
            return updater::dispatch(u, v, out, backend, [this](const std::vector<std::string>& args) {
                legacyCalls.push_back(args);
                return legacyCode;
            }, m_root);
        };
    }
    auto writeFile(const std::string& path, const std::string& text) -> void {
        fs::create_directories(fs::path(m_root + "/" + path).parent_path());
        std::ofstream(m_root + "/" + path) << text;
    }

    FakeBackend backend;
    std::vector<std::vector<std::string>> legacyCalls;
    int legacyCode = 0;
    std::string m_root;
};

}  // namespace

// --- the table ---------------------------------------------------------------------------------

TEST(UpdaterSpec, TableNamesExamplesDescribe) {
    const auto spec = updater::makeUpdater().spec;
    EXPECT_TRUE(spec.validate().empty()) << spec.validate().front();
    const auto names = rp::cli::lintNames(spec);
    EXPECT_TRUE(names.empty()) << names.front();
    const auto examples = rp::cli::checkExamples(spec);
    EXPECT_TRUE(examples.empty()) << examples.front();
    const auto describe = rp::cli::testing::checkDescribe(rp::cli::describe(spec));
    EXPECT_TRUE(describe.empty()) << describe.front();
}

TEST(UpdaterSpec, KindsOfActions) {
    const auto spec = updater::makeUpdater().spec;
    for (const char* a : {"current", "list", "list_nb", "list_prod", "md5"}) {
        EXPECT_EQ(spec.findAction(a)->kindOf(), rp::cli::Kind::Read) << a;
    }
    for (const char* a : {"download", "download_nb", "download_prod", "install", "last", "webcontrol"}) {
        EXPECT_EQ(spec.findAction(a)->kindOf(), rp::cli::Kind::Destructive) << a;
    }
}

// -v is --progress of the updater; --verbose is the standard one of rp-cli
TEST(UpdaterSpec, ProgressAndVerbose) {
    const auto spec = updater::makeUpdater().spec;
    ASSERT_NE(spec.findOption("progress"), nullptr);
    EXPECT_EQ(spec.findOption("progress")->shortLetter(), 'v');
    for (const char* s : {"json", "quiet", "verbose", "help", "version", "describe"}) {
        EXPECT_TRUE(spec.hasStandard(s)) << s;
    }
}

// Every form of the old parser is a form of the table: --help and --describe show all of them.
TEST(UpdaterSpec, EveryOldFormIsInTheTable) {
    const auto spec = updater::makeUpdater().spec;
    std::set<std::string> forms;
    for (const auto& a : spec.actions()) {
        forms.insert(a.aliases().begin(), a.aliases().end());
    }
    for (const auto& o : spec.options()) {
        forms.insert("--" + o.name());
        if (o.shortLetter() != 0) {
            forms.insert(std::string("-") + o.shortLetter());
        }
        forms.insert(o.aliases().begin(), o.aliases().end());
    }
    for (const struct option* o = legacyLongOptions(); o->name != nullptr; ++o) {
        EXPECT_TRUE(forms.count(std::string("--") + o->name)) << o->name;
        EXPECT_TRUE(forms.count(std::string("-") + static_cast<char>(o->val))) << static_cast<char>(o->val);
    }
    for (const char* c = legacyShortOptions(); *c != 0; ++c) {
        if (*c != ':') {
            EXPECT_TRUE(forms.count(std::string("-") + *c)) << *c;
        }
    }
}

// --- the old parser, as the scripts use it --------------------------------------------------------

TEST(OldParser, FormsOfTheScripts) {
    auto o = oldParse({"-ve"});
    EXPECT_EQ(o.mode, LAST_INSTALL);
    EXPECT_TRUE(o.verbose);
    o = oldParse({"-ev"});
    EXPECT_EQ(o.mode, LAST_INSTALL);
    EXPECT_TRUE(o.verbose);
    o = oldParse({"-e"});
    EXPECT_EQ(o.mode, LAST_INSTALL);
    EXPECT_FALSE(o.verbose);
    o = oldParse({"-n", "902"});
    EXPECT_EQ(o.mode, DOWNLOAD_NB);
    EXPECT_EQ(o.nbBuildNumber, "902");
    o = oldParse({"-vn902"});
    EXPECT_EQ(o.mode, DOWNLOAD_NB);
    EXPECT_EQ(o.nbBuildNumber, "902");
    EXPECT_TRUE(o.verbose);
    o = oldParse({"--install=ecosystem-2.07-902-1a2b3c4d5.zip"});
    EXPECT_EQ(o.mode, INSTALL);
    EXPECT_EQ(o.installFileName, "ecosystem-2.07-902-1a2b3c4d5.zip");
    o = oldParse({"--verb", "-l"});
    EXPECT_EQ(o.mode, LIST_LOCAL);
    EXPECT_TRUE(o.verbose);
    o = oldParse({"-w"});
    EXPECT_TRUE(o.webcontrol);
    EXPECT_TRUE(oldParse({"-l", "-r"}).error);
}

// --- the text mode of the table: the old body with the old form -----------------------------------

TEST_F(UpdaterTool, TextModeRunsTheOldBody) {
    struct Case {
        std::vector<std::string> args;
        std::vector<std::string> legacy;
    };
    const std::vector<Case> cases = {
        {{"-l", "--quiet"}, {"-l"}},
        {{"-r", "--quiet"}, {"-r"}},
        {{"-p", "-a", "u:p", "--quiet"}, {"-a", "u:p", "-p"}},
        {{"-n", "902", "-v", "--quiet"}, {"-v", "-n", "902"}},
        {{"-i", "902", "-v", "-s", "--quiet"}, {"-v", "-s", "-i", "902"}},
        {{"-e", "--progress", "--quiet"}, {"-v", "-e"}},
        {{"-e", "-v", "--short_verbose"}, {"-v", "-s", "-e"}},
        {{"-e", "--verbose"}, {"-e"}},  // the --verbose of rp-cli is not the old -v
        {{"-l"}, {"-l"}},
        {{"-w"}, {"-w"}},
        {{"-m", "a,b", "--quiet"}, {"-m", "a,b"}},
        {{"-d", "https://x/ecosystem-2.07-902-1a2b3c4d5.zip", "--quiet"}, {"-d", "https://x/ecosystem-2.07-902-1a2b3c4d5.zip"}},
        {{"-t", "12", "--quiet"}, {"-t", "12"}},
        {{"-w", "--quiet"}, {"-w"}},
        {{"--quiet"}, {}},  // no action: the old usage
    };
    for (const auto& c : cases) {
        legacyCalls.clear();
        const auto r = run(c.args);
        EXPECT_EQ(r.exitCode, 0) << c.args.front() << r.err;
        ASSERT_EQ(legacyCalls.size(), 1u) << c.args.front();
        EXPECT_EQ(legacyCalls[0], c.legacy) << c.args.front();
    }
}

// The old form made from the table means the same to the old parser as the form of the scripts.
TEST_F(UpdaterTool, LegacyArgsParseLikeTheOldForm) {
    run({"-e", "-v", "--quiet"});
    ASSERT_EQ(legacyCalls.size(), 1u);
    const auto made = oldParse(legacyCalls[0]);
    const auto script = oldParse({"-ve"});
    EXPECT_EQ(made.mode, script.mode);
    EXPECT_EQ(made.verbose, script.verbose);
}

TEST_F(UpdaterTool, TextModeKeepsTheOldExitCode) {
    legacyCode = -1;
    const auto r = run({"-l", "--quiet"});
    EXPECT_EQ(r.exitCode & 0xff, 255);
    EXPECT_EQ(r.out, "");
}

TEST_F(UpdaterTool, CurrentText) {
    writeFile("opt/redpitaya/version.txt",
              "##############################################################################\n"
              "# Red Pitaya GNU/Linux Ecosystem\n"
              "# Version: 2.07-1a2b3c4d5\n"
              "# Build: 902\n"
              "# Branch: unify/dev\n"
              "# Commit: 1a2b3c4d5e6f\n"
              "##############################################################################\n");
    writeFile("root/.version", "3.05.78\n");
    const auto r = run({"--current"});
    EXPECT_EQ(r.exitCode, 0) << r.err;
    EXPECT_EQ(r.out, "Version: 2.07-1a2b3c4d5\nBuild: 902\nCommit: 1a2b3c4d5e6f\nOS: 3.05.78\n");
    EXPECT_TRUE(legacyCalls.empty());
}

TEST_F(UpdaterTool, CurrentTextWithoutFiles) {
    const auto r = run({"--current"});
    EXPECT_EQ(r.exitCode, 0) << r.err;
    EXPECT_EQ(r.out, "Version: unknown\nBuild: unknown\nCommit: unknown\nOS: unknown\n");
}

// --- JSON ------------------------------------------------------------------------------------------

TEST_F(UpdaterTool, CurrentJsonIsTheDefault) {
    writeFile("opt/redpitaya/version.txt", "# Version: 2.07-1a2b3c4d5\n# Build: devbuild\n");
    for (const auto& args : std::vector<std::vector<std::string>>{{"--json"}, {"--current", "--json"}}) {
        const auto r = run(args);
        EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
        EXPECT_TRUE(has(r.out, R"("result":{"version":"2.07-1a2b3c4d5","build":null,"commit":null,"os":null})")) << r.out;
    }
    EXPECT_TRUE(legacyCalls.empty());
}

TEST_F(UpdaterTool, ListLocalJson) {
    const auto r = run({"-l", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, R"("directory":"/home/redpitaya/ecosystems")")) << r.out;
    EXPECT_TRUE(has(r.out, R"({"name":"ecosystem-2.07-901-1a2b3c4d5.zip","version":"2.07","build":901,"commit":"1a2b3c4d5","size_bytes":123456789,"valid":true})"))
        << r.out;
    EXPECT_TRUE(has(r.out, R"({"name":"ecosystem-2.07-902-abcdef012.zip","version":"2.07","build":902,"commit":"abcdef012","size_bytes":null,"valid":false})"))
        << r.out;
    EXPECT_EQ(backend.serverCalls, 0);
    EXPECT_TRUE(legacyCalls.empty());
}

TEST_F(UpdaterTool, ListLocalEmptyAndOddNames) {
    backend.local = {};
    auto r = run({"--list", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"("ecosystems":[])")) << r.out;
    backend.local = {{"ecosystem-custom.zip", false, 10}};
    r = run({"-l", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"({"name":"ecosystem-custom.zip","version":null,"build":null,"commit":null,"size_bytes":10,"valid":false})")) << r.out;
}

// -v/-s are accepted with a listing and change nothing in JSON mode
TEST_F(UpdaterTool, ProgressWithJson) {
    for (const auto& args : std::vector<std::vector<std::string>>{{"-l", "--json", "-v"}, {"--progress", "-l", "--json"}, {"-l", "-v", "-s", "--json"}}) {
        const auto r = run(args);
        EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
        EXPECT_TRUE(has(r.out, R"("ok":true)")) << r.out;
        EXPECT_EQ(r.err, "") << args.front();
    }
}

TEST_F(UpdaterTool, ListNightlyJson) {
    const auto r = run({"-r", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, R"("server":"https://downloads.redpitaya.com/downloads/Unify/nightly_builds/")")) << r.out;
    EXPECT_TRUE(has(r.out,
                    R"({"name":"ecosystem-2.07-903-0000000bb.zip","version":"2.07","build":903,"commit":"0000000bb","url":"https://downloads.redpitaya.com/downloads/Unify/nightly_builds/ecosystem-2.07-903-0000000bb.zip"})"))
        << r.out;
    EXPECT_TRUE(has(r.out, R"("latest":"ecosystem-2.07-903-0000000bb.zip")")) << r.out;
    EXPECT_EQ(backend.serverCalls, 1);
}

TEST_F(UpdaterTool, ListNightlyEmpty) {
    backend.nightly = {};
    const auto r = run({"--list_nb", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"("builds":[],"latest":null)")) << r.out;
}

TEST_F(UpdaterTool, ServerFailureIsIo) {
    backend.serverOk = false;
    for (const auto& args : std::vector<std::vector<std::string>>{{"-r", "--json"}, {"-p", "--json"}, {"-n", "902", "--json"}, {"-e", "--json"}}) {
        const auto r = run(args);
        EXPECT_EQ(r.exitCode, 10) << r.out;
        EXPECT_TRUE(has(r.out, R"("name":"E_IO")")) << r.out;
        EXPECT_TRUE(has(r.out, R"("server":"https://downloads.redpitaya.com/)")) << r.out;
    }
}

TEST_F(UpdaterTool, ListProductionLogin) {
    backend.cred = {"fileuser", "filepass"};
    auto r = run({"-p", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(backend.user, "fileuser");
    EXPECT_EQ(backend.password, "filepass");
    EXPECT_TRUE(has(r.out, R"("version":"2.05","build":12,"commit":"0123456ab_9876543cd")")) << r.out;
    EXPECT_FALSE(has(r.out, "filepass"));

    r = run({"-p", "-a", "me:secret", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(backend.user, "me");
    EXPECT_EQ(backend.password, "secret");
    EXPECT_FALSE(has(r.out, "secret"));

    backend.cred = {"only one line"};
    r = run({"-p", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(backend.user, "");
    EXPECT_EQ(backend.password, "");
}

TEST_F(UpdaterTool, BadAuthIsParam) {
    for (const char* auth : {"nocolon", "a:b:c"}) {
        const auto r = run({"-p", "-a", auth, "--json"});
        EXPECT_EQ(r.exitCode, 2) << r.out;
        EXPECT_TRUE(has(r.out, R"("name":"E_PARAM")")) << r.out;
    }
    EXPECT_EQ(backend.serverCalls, 0);
}

// -a only with the production server
TEST_F(UpdaterTool, AuthOnlyWithProduction) {
    const auto r = run({"-l", "-a", "u:p", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
}

// the websocket mode (a service) has no JSON form
TEST_F(UpdaterTool, NoJsonFormForWebcontrol) {
    const auto r = run({"-w", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
    EXPECT_TRUE(has(r.out, "has no JSON form")) << r.out;
    EXPECT_TRUE(legacyCalls.empty());
}

TEST_F(UpdaterTool, Md5Json) {
    const auto r = run({"-m", "/a,/missing", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, R"("files":[{"path":"/a","md5":"md5-of-/a"},{"path":"/missing","md5":null}])")) << r.out;
}

TEST_F(UpdaterTool, DownloadNightlyByNumberAndName) {
    auto r = run({"-n", "903", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    ASSERT_EQ(backend.downloads.size(), 1u);
    EXPECT_EQ(backend.downloads[0], "https://downloads.redpitaya.com/downloads/Unify/nightly_builds/ecosystem-2.07-903-0000000bb.zip");
    EXPECT_TRUE(has(r.out, R"("result":{"file":"ecosystem-2.07-903-0000000bb.zip","path":"/home/redpitaya/ecosystems/ecosystem-2.07-903-0000000bb.zip","size_bytes":1000,"valid":true,"downloaded":true})")) << r.out;
    r = run({"-n", "ecosystem-2.07-900-0000000aa.zip", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_EQ(backend.serverCalls, 1);  // a file name needs no list
    r = run({"-n", "777", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
    r = run({"-n", "abc", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
    backend.downloadOk = false;
    r = run({"-n", "903", "--json"});
    EXPECT_EQ(r.exitCode, 10) << r.out;
}

TEST_F(UpdaterTool, DownloadProductionAndUrl) {
    backend.cred = {"fu", "fp"};
    auto r = run({"-t", "12", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_EQ(backend.downloads.back(), "https://downloads.redpitaya.com/production/ecosystem/ecosystem-2.05-12-0123456ab_9876543cd.zip");
    EXPECT_EQ(backend.password, "fp");
    EXPECT_FALSE(has(r.out, "fp\""));
    r = run({"-d", "https://x.y/ecosystem-2.07-1-0000000aa.zip", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out;
    EXPECT_TRUE(has(r.out, R"("file":"ecosystem-2.07-1-0000000aa.zip")")) << r.out;
    r = run({"-d", "not-a-url", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
}

TEST_F(UpdaterTool, InstallJson) {
    writeFile("root/.version", "2.07\n");
    auto r = run({"-i", "901", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    ASSERT_EQ(backend.installed.size(), 1u);
    EXPECT_EQ(backend.installed[0], "ecosystem-2.07-901-1a2b3c4d5.zip");
    EXPECT_TRUE(has(r.out, R"("result":{"installed":"ecosystem-2.07-901-1a2b3c4d5.zip","reboot_required":true,"os_matches":true})")) << r.out;
    r = run({"-i", "555", "--json"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
    EXPECT_EQ(backend.installed.size(), 1u);
    backend.installCode = 8;
    r = run({"-i", "901", "--json"});
    EXPECT_EQ(r.exitCode, 1) << r.out;
}

TEST_F(UpdaterTool, LastJson) {
    auto r = run({"-e", "--json"});
    EXPECT_EQ(r.exitCode, 0) << r.out << r.err;
    EXPECT_TRUE(has(r.out, R"("downloaded":true)")) << r.out;
    EXPECT_TRUE(has(r.out, R"("installed":"ecosystem-2.07-903-0000000bb.zip","reboot_required":true,"os_matches":null)")) << r.out;
    r = run({"-e", "--json"});  // there already: no second download
    EXPECT_EQ(backend.downloads.size(), 1u);
    EXPECT_TRUE(has(r.out, R"("downloaded":false)")) << r.out;
    backend.downloaded.clear();
    backend.downloadOk = false;
    r = run({"-e", "--json"});
    EXPECT_EQ(r.exitCode, 10) << r.out;
    EXPECT_EQ(backend.installed.size(), 2u);
}

// clusters and attached values of the old parser are not forms of the table
TEST_F(UpdaterTool, ClustersAreParam) {
    EXPECT_EQ(run({"-n902"}).exitCode, 2);
    const auto r = run({"-ve"});
    EXPECT_EQ(r.exitCode, 2) << r.out;
    EXPECT_TRUE(legacyCalls.empty());
}

TEST_F(UpdaterTool, HelpShowsProgress) {
    const auto r = run({"--help"});
    EXPECT_EQ(r.exitCode, 0);
    EXPECT_TRUE(has(r.out, "--progress")) << r.out;
    EXPECT_TRUE(has(r.out, "the old -v")) << r.out;
    EXPECT_TRUE(has(r.out, "--list_nb")) << r.out;
    EXPECT_TRUE(legacyCalls.empty());
}

TEST_F(UpdaterTool, Examples) {
    backend.cred = {};
    const auto u = updater::makeUpdater();
    std::vector<rp::cli::testing::ExampleRun> runs;
    const auto problems = rp::cli::testing::runExamples(u.spec, body(u), &runs);
    EXPECT_TRUE(problems.empty()) << problems.front();
    EXPECT_EQ(runs.size(), 5u);
}

// --- file names ------------------------------------------------------------------------------------

TEST(EcosystemName, Parts) {
    auto p = updater::parseEcosystemName("ecosystem-2.07-902-1a2b3c4d5.zip");
    EXPECT_EQ(p.version, "2.07");
    EXPECT_EQ(p.build, 902u);
    EXPECT_EQ(p.commit, "1a2b3c4d5");
    p = updater::parseEcosystemName("ecosystem-10.00-12345-ABCDEF123_0123456ab.zip");
    EXPECT_EQ(p.version, "10.00");
    EXPECT_EQ(p.build, 12345u);
    EXPECT_EQ(p.commit, "ABCDEF123_0123456ab");
    for (const char* odd : {"ecosystem.zip", "ecosystem-2.07-902-1a2b3c4d5.tar", "x-2.07-902-1a2b3c4d5.zip", "ecosystem-2.07-x-1a2b3c4d5.zip"}) {
        p = updater::parseEcosystemName(odd);
        EXPECT_FALSE(p.version || p.build || p.commit) << odd;
    }
}
