/**
 * @brief The option table of the updater tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "updater_spec.h"

#include <stdexcept>

namespace updater {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::ToolSpec;
using rp::cli::Type;

namespace {

auto declareFields(ToolSpec& spec, UpdaterFields& f) -> void {
    auto& l = f.local;
    l.directory = spec.field("directory", FieldType::String, "Where the downloaded ecosystems are kept").action("list");
    l.name = spec.field("ecosystems[].name", FieldType::String, "File name of the ecosystem archive").action("list");
    l.version = spec.field("ecosystems[].version", FieldType::String, "Version from the file name (\"2.07\"); null: not in the usual form").action("list").nullable();
    l.build = spec.field("ecosystems[].build", FieldType::UInt, "Build number from the file name; null: not in the usual form").action("list").nullable();
    l.commit = spec.field("ecosystems[].commit", FieldType::String, "Commit from the file name; null: not in the usual form").action("list").nullable();
    l.sizeBytes = spec.field("ecosystems[].size_bytes", FieldType::UInt, "Size of the archive; null: could not be read").unit("B").action("list").nullable();
    l.valid = spec.field("ecosystems[].valid", FieldType::Bool, "The archive is complete: md5.txt matches boot.bin, u-boot.scr and uImage ([OK] of the text form)")
                  .action("list");

    for (auto* r : {&f.nightly, &f.production}) {
        const char* action = r == &f.nightly ? "list_nb" : "list_prod";
        r->server = spec.field("server", FieldType::String, "The folder on the server that was listed").action(action);
        r->name = spec.field("builds[].name", FieldType::String, "File name of the ecosystem archive, oldest first").action(action);
        r->version = spec.field("builds[].version", FieldType::String, "Version from the file name; null: not in the usual form").action(action).nullable();
        r->build = spec.field("builds[].build", FieldType::UInt, "Build number from the file name; null: not in the usual form").action(action).nullable();
        r->commit = spec.field("builds[].commit", FieldType::String, "Commit from the file name; null: not in the usual form").action(action).nullable();
        r->url = spec.field("builds[].url", FieldType::String, "Where to download it").action(action);
        r->latest = spec.field("latest", FieldType::String, "The newest one (the last of the list; -e installs it for the nightly builds); null: none").action(action).nullable();
    }

    f.md5Path = spec.field("files[].path", FieldType::String, "The file as given").action("md5");
    f.md5Hash = spec.field("files[].md5", FieldType::String, "Its md5; null: could not be read").action("md5").nullable();
    for (const char* action : {"download", "download_nb", "download_prod", "last"}) {
        UpdaterFields::Download d;
        d.file = spec.field("file", FieldType::String, "File name of the ecosystem archive").action(action);
        d.path = spec.field("path", FieldType::String, "Where it is on the board").action(action);
        d.sizeBytes = spec.field("size_bytes", FieldType::UInt, "Its size; null: could not be read").unit("B").action(action).nullable();
        d.valid = spec.field("valid", FieldType::Bool, "The archive is complete (md5.txt matches)").action(action);
        d.downloaded = spec.field("downloaded", FieldType::Bool, "Downloaded now (false: -e found it there already)").action(action);
        f.downloads.emplace_back(action, d);
    }
    for (const char* action : {"install", "last"}) {
        UpdaterFields::Install i;
        i.file = spec.field("installed", FieldType::String, "The ecosystem archive that was installed").action(action);
        i.reboot = spec.field("reboot_required", FieldType::Bool, "The board must be rebooted to use it").action(action);
        i.osMatches = spec.field("os_matches", FieldType::Bool, "The name of the archive has the OS version of /root/.version (else the old warning)").action(action).nullable();
        f.installs.emplace_back(action, i);
    }

    auto& c = f.current;
    c.version = spec.field("version", FieldType::String, "\"Version:\" of /opt/redpitaya/version.txt; null: not found").action("current").nullable();
    c.build = spec.field("build", FieldType::UInt, "\"Build:\" of /opt/redpitaya/version.txt; null: not found or not a number").action("current").nullable();
    c.commit = spec.field("commit", FieldType::String, "\"Commit:\" of /opt/redpitaya/version.txt; null: not found").action("current").nullable();
    c.os = spec.field("os", FieldType::String, "Version of the OS image (first line of /root/.version); null: not found").action("current").nullable();
}

}  // namespace

auto makeUpdater() -> Updater {
    Updater u{ToolSpec("updater", "List, download and install the ecosystem of the board."), {}};
    ToolSpec& spec = u.spec;
    spec.description(
        "The whole command line is parsed by the option table: separate options only (-e -v, not -ve; -n 902, not -n902). "
        "-v/--progress shows the progress of a download, an unzip and an install (the old -v); --verbose is the one of rp-cli. "
        "Without --json every action prints its old text through the old code. With --json every action but -w gives one JSON line; "
        "download, install and -e change the board (Destructive). An unreachable server is E_IO.");

    spec.option("progress").shortName('v').help("Show the progress of a download, an unzip and an install (the old -v)");
    spec.option("short_progress").shortName('s').alias("--short_verbose").help("With -v: redraw the progress only every 5 %");
    spec.option("auth").shortName('a').type(Type::String).valueName("USER:PASSWORD").help(
        "Login of the production server (-p, -t); default: the two lines of /opt/redpitaya/prod_cred.txt");

    const auto progress = [](rp::cli::ActionSpec& a) -> rp::cli::ActionSpec& { return a.option("progress").option("short_progress"); };

    spec.action("current").alias("--current").noOptions().help("Show the installed ecosystem (version, build, commit) and the OS version").isDefault(true);
    progress(spec.action("list").alias("-l").alias("--list")).help("List the ecosystems downloaded to the board (/home/redpitaya/ecosystems) and check them");
    progress(spec.action("list_nb").alias("-r").alias("--list_nb")).help("List the nightly builds on the server (needs the network)");
    progress(spec.action("list_prod").alias("-p").alias("--list_prod")).option("auth").help("List the production builds on the server (needs the network and a login)");
    progress(spec.action("md5").alias("-m").alias("--md5")).arg("files", Type::String, "Files, comma-separated").help("Print the md5 of the files");
    progress(spec.action("download").alias("-d").alias("--download"))
        .arg("url", Type::String, "URL of an ecosystem .zip (http or https)")
        .kind(Kind::Destructive)
        .help("Download a file to /home/redpitaya/ecosystems");
    progress(spec.action("download_nb").alias("-n").alias("--download_nb"))
        .arg("build", Type::String, "Build number or file name of the ecosystem")
        .kind(Kind::Destructive)
        .help("Download a nightly build by its number or file name");
    progress(spec.action("download_prod").alias("-t").alias("--download_prod"))
        .option("auth")
        .arg("build", Type::String, "Build number or file name of the ecosystem")
        .kind(Kind::Destructive)
        .help("Download a production build by its number or file name");
    progress(spec.action("install").alias("-i").alias("--install"))
        .arg("build", Type::String, "Build number or file name of a downloaded ecosystem")
        .kind(Kind::Destructive)
        .help("Install a downloaded ecosystem on the SD card; stops nginx, needs a reboot");
    progress(spec.action("last").alias("-e").alias("--last"))
        .kind(Kind::Destructive)
        .help("Download the newest nightly build (if not there yet) and install it; needs a reboot");
    spec.action("webcontrol")
        .alias("-w")
        .alias("--webcontrol")
        .noOptions()
        .kind(Kind::Destructive)
        .help("Websocket control mode on port 9092 for the updater web application (a service; no JSON form)");

    declareFields(spec, u.fields);

    // runnableOnMock: the fakes of the unit tests answer the listings, no board state is needed
    spec.example({"--current --json", "The installed ecosystem and OS version", true});
    spec.example({"-l --json", "The ecosystems downloaded to the board, with their size and check", true});
    spec.example({"-r --json", "The nightly builds on the server; latest is the one -e would install", true});
    spec.example({"-p -a USER:PASSWORD --json", "The production builds on the server", true});
    spec.example({"-m /opt/redpitaya/version.txt --json", "The md5 of a file", true});
    spec.example({"-e -v", "Download and install the newest nightly build with progress (was -ve); then reboot", false});
    spec.example({"-i 902 --json", "Install the downloaded build 902; the result says a reboot is needed", false});
    spec.example({"-n 902 -v", "Download nightly build 902 to /home/redpitaya/ecosystems", false});
    spec.example({"-i 902 -v", "Install the downloaded build 902; then reboot", false});
    spec.addStandardOptions();
    return u;
}

}  // namespace updater

namespace updater {

auto UpdaterFields::download(const std::string& action) const -> const Download& {
    for (const auto& [name, d] : downloads) {
        if (name == action) {
            return d;
        }
    }
    throw std::out_of_range("no download fields for " + action);
}

auto UpdaterFields::install(const std::string& action) const -> const Install& {
    for (const auto& [name, i] : installs) {
        if (name == action) {
            return i;
        }
    }
    throw std::out_of_range("no install fields for " + action);
}

}  // namespace updater
