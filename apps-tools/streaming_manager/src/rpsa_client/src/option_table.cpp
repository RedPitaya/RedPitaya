/**
 * @brief The one table of the options of rpsa_client.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "option_table.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

#include "rp-cli/json.h"

namespace ClientOptions {

namespace {

constexpr double NONE = NAN;
constexpr unsigned D = DETECT, C = CONFIG, R = REMOTE, S = STREAM, O = DAC, G = GPIO;
// the overview lists them (Common options); getopt takes them through the rows of the modes
constexpr unsigned OVERVIEW = 0;

const char* kHostsHelp = "the boards (default: the first board found)";
const char* kRepeatHelp = "how many times: 1-1000000 or inf (default 1)";

}  // namespace

auto modes() -> const std::vector<ModeRow>& {
    static const std::vector<ModeRow> m = {
        {DETECT, "detect", 'd', "detect", {}, "Find the boards on the network (they announce themselves on UDP port 18902)"},
        {CONFIG, "config", 'c', "config", {}, "Read and write the settings of the boards"},
        {REMOTE, "remote", 'r', "remote", {}, "Start and stop the streams of the boards (the data goes to another client or to files on the board)"},
        {STREAM, "stream", 's', "streaming", {}, "Stream the ADC of the boards into files here"},
        {DAC, "dac", 'o', "out_streaming", {"out-streaming"}, "Play a file here on the DAC of the boards"},
        {GPIO, "gpio", 'G', "gpio", {}, "Record the GPIO input of one board here, play a file on its GPIO output"},
    };
    return m;
}

auto rows() -> const std::vector<OptionRow>& {
    // clang-format off
    static const std::vector<OptionRow> r = {
        // ---- the overview: Common options (the modes take them through their own rows below)
        {0, OVERVIEW, 'h', "hosts", {}, 0, true, "-h, --hosts=IP[,IP]", "the boards; without it the first board that answers the broadcast",
         "", "", "", {}, NONE, NONE, "", false, false, ""},
        {0, OVERVIEW, 'v', "verbose", {}, 0, false, "-v, --verbose", "report every step", "", "", "", {}, NONE, NONE, "", false, false, ""},
        {ALL_MODES, OVERVIEW, 'q', "quiet", {}, 'q', false, "-q, --quiet", "only the errors and the result (no progress line)",
         "quiet", "flag", "", {}, NONE, NONE, "", false, false, ""},
        {ALL_MODES, OVERVIEW, 0, "reply-timeout", {}, 'R', true, "    --reply-timeout=T", "how long an answer of a board is waited for (default 10s)",
         "reply_timeout", "duration", "ms", {}, 1, 3600000, "10s", false, false, "How long an answer of a board is waited for: milliseconds, or 500ms, 5s, 1m"},
        {ALL_MODES, OVERVIEW, 0, "json", {}, 'J', false, "    --json",
         "the events as JSON Lines on stdout, one object a line: board (-d),\n"
         "settings, setting, set (-c), status, remote (-r), start, progress every\n"
         "second, part, done (-s -o -G), error, summary, exit with the code;\n"
         "everything else goes to stderr",
         "json", "flag", "", {}, NONE, NONE, "", false, false,
         "The events as JSON Lines on stdout: board, settings, setting, set, status, remote, start, progress, part, done, error, summary, exit "
         "(the last, with the exit code); everything else goes to stderr"},

        // ---- detect
        {D, D, 'd', "detect", {}, 'd', false, "-d, --detect", "the mode", "", "", "", {}, NONE, NONE, "", false, false, ""},
        {D, D, 't', "timeout", {}, 't', true, "-t, --timeout=SEC", "how long to listen, seconds or 500ms, 5s (default 5)",
         "listen_time", "duration", "ms", {}, 1, 3600000, "5s", false, false, "How long to listen for the boards: seconds, or 500ms, 5s"},

        // ---- config
        {C, C, 'c', "config", {}, 'c', false, "-c, --config", "the mode", "", "", "", {}, NONE, NONE, "", false, false, ""},
        {C, C, 'h', "hosts", {}, 'h', true, "-h, --hosts=IP[,IP]", kHostsHelp,
         "hosts", "string", "", {}, NONE, NONE, "", false, false, "The boards: IPv4 addresses separated by commas (default: the first board that answers the broadcast)"},
        {C, C, 'g', "get", {}, 'g', true, "-g, --get=WHAT",
         "read all the settings:\n"
         "  V   JSON on the screen\n"
         "  V1  JSON on the screen, the values only\n"
         "  VV  a table on the screen with the meaning of the values\n"
         "  F   into configs/config_<IP>.json here",
         "get", "enum", "", {"V", "V1", "VV", "F"}, NONE, NONE, "", false, false,
         "Read all the settings: V JSON, V1 JSON of the values only, VV a table with the meaning of the values, F into configs/config_<IP>.json here"},
        {C, C, 's', "set", {}, 's', true, "-s, --set=WHERE",
         "write all the settings of FILE to the boards:\n"
         "  M   for now (the board forgets them on a restart)\n"
         "  F   and save them in the config file of the board",
         "set", "enum", "", {"M", "F"}, NONE, NONE, "", false, false,
         "Write all the settings of --config_file to the boards: M for now, F also into the config file of the board"},
        {C, C, 'f', "config_file", {"config-file"}, 'f', true, "-f, --config_file=FILE", "the settings to write (default config.json)",
         "config_file", "path", "", {}, NONE, NONE, "config.json", false, false, ""},
        {C, C, 'i', nullptr, {}, 'i', true, "-i NAME", "read a setting",
         "item", "string", "", {}, NONE, NONE, "", false, true,
         "NAME reads a setting, NAME=VALUE writes it (the value is all after the first =); several run in their order over one connection"},
        {0, C, 0, nullptr, {}, 0, true, "-i NAME=VALUE",
         "write a setting (the value is all after the first =);\n"
         "the board refuses a wrong value\n"
         "several -i run in their order over one connection; a refused\n"
         "one does not stop the others (exit code 3 at the end); several\n"
         "reads print NAME=VALUE lines",
         "", "", "", {}, NONE, NONE, "", false, false, ""},
        {C, C, 'w', "write", {}, 'w', false, "-w, --write",
         "with -i NAME: also into configs/config_<IP>.json here;\n"
         "with -i NAME=VALUE: also into the config file of the board",
         "write", "flag", "", {}, NONE, NONE, "", false, false, ""},
        {C, C, 'v', "verbose", {}, 'v', false, "-v, --verbose", "report every step", "verbose", "flag", "", {}, NONE, NONE, "", false, false, ""},

        // ---- remote
        {R, R, 'r', "remote", {}, 'r', false, "-r, --remote", "the mode", "", "", "", {}, NONE, NONE, "", false, false, ""},
        {R, R, 'h', "hosts", {}, 'h', true, "-h, --hosts=IP[,IP]", kHostsHelp, "hosts", "string", "", {}, NONE, NONE, "", false, false, ""},
        {R, R, 'm', "mode", {}, 'm', true, "-m, --mode=COMMAND",
         "start            start the ADC stream\n"
         "stop             stop the ADC stream\n"
         "start_stop       start the ADC stream, stop it after --timeout\n"
         "start_dac        start the DAC stream\n"
         "stop_dac         stop the DAC stream\n"
         "start_stop_dac   start the DAC stream, stop it after --timeout\n"
         "start_gpio_in    start the GPIO input  (stop_gpio_in to stop it)\n"
         "start_gpio_out   start the GPIO output (stop_gpio_out to stop it)\n"
         "  with gpio_in_pass_mode / gpio_out_pass_mode=FILE the board writes\n"
         "  or plays a file of its own (%P --help gpio)\n"
         "watch            follow the recordings of the boards on their SD cards:\n"
         "  a panel (a line a board every 5 s without a terminal) until they end;\n"
         "  leaving does not stop them. start_stop shows it while it waits\n"
         "status           the recordings once, key=value lines for scripts",
         "command", "enum", "",
         {"start", "stop", "start_stop", "start_dac", "stop_dac", "start_stop_dac", "start_gpio_in", "stop_gpio_in", "start_gpio_out", "stop_gpio_out", "watch", "status"},
         NONE, NONE, "", true, false,
         "The command: start/stop the ADC, DAC, GPIO input or output stream; start_stop and start_stop_dac stop after --timeout; "
         "watch follows the recordings on the SD cards; status prints them once"},
        {R, R, 't', "timeout", {}, 't', true, "-t, --timeout=MSEC", "for start_stop and start_stop_dac, milliseconds or 5s, 2m (default 1000)",
         "timeout", "duration", "ms", {}, 1, 268435455, "", false, false,
         "remote: how long start_stop and start_stop_dac run (default 1000 ms); stream, gpio: stop after this time (default: until Ctrl+C)"},
        {R, R, 'v', "verbose", {}, 'v', false, "-v, --verbose", "report every step", "verbose", "flag", "", {}, NONE, NONE, "", false, false, ""},

        // ---- stream
        {S, S, 's', "streaming", {}, 's', false, "-s, --streaming", "the mode", "", "", "", {}, NONE, NONE, "", false, false, ""},
        {S, S, 'h', "hosts", {}, 'h', true, "-h, --hosts=IP[,IP]", kHostsHelp, "hosts", "string", "", {}, NONE, NONE, "", false, false, ""},
        {S, S, 'f', "format", {}, 'f', true, "-f, --format=FORMAT", "tdms, wav, csv or bin (%P --help formats)",
         "format", "enum", "", {"tdms", "wav", "csv", "bin"}, NONE, NONE, "", true, false, "The format of the files"},
        {S, S, 'd', "dir", {}, 'd', true, "-d, --dir=DIR", "where the files go (default: here)",
         "dir", "path", "", {}, NONE, NONE, ".", false, false, ""},
        {S, S, 'l', "limit", {}, 'l', true, "-l, --limit=SAMPLES", "stop after this many samples per channel, 1-18446744073709551615 (default: no limit)",
         "limit", "uint", "samples", {}, 1, 18446744073709551615.0, "", false, false,
         "stream: stop after this many samples per channel; gpio: stop the input after this many samples (default: no limit)"},
        {S, S, 'm', "mode", {}, 'm', true, "-m, --mode=MODE",
         "raw   the ADC codes, 8 or 16 bit (default)\n"
         "volt  volts as floating point (wav: limited to -1..1); the volts are\n"
         "      right with the calibration of the board on (use_calib=ON, the default)",
         "values", "enum", "", {"raw", "volt"}, NONE, NONE, "raw", false, false, "raw: the ADC codes; volt: volts as floating point"},
        {S, S, 't', "timeout", {}, 't', true, "-t, --timeout=MSEC", "stop after this time, milliseconds or 10s, 2m (default: until Ctrl+C)",
         "timeout", "duration", "ms", {}, 1, 268435455, "", false, false, ""},
        {S, S, 0, "limit-time", {}, 1001, true, "    --limit-time=T",
         "stop the file after T of the time line of the stream (trigger waits\n"
         "count): seconds, or 90s, 10m, 2h; taken at a buffer. A trigger that\n"
         "never comes: the file ends on the clock about 2 s after T",
         "limit_time", "duration", "s", {}, 0, 31622400, "", false, false, ""},
        {S, S, 0, "limit-size", {}, 1002, true, "    --limit-size=SIZE", "stop before the data of the file would go over SIZE: bytes, or 500M, 2G",
         "limit_size", "size", "B", {}, 1, NONE, "", false, false, ""},
        {S, S, 0, "split", {}, 1003, true, "    --split=SIZE|T",
         "the file in parts of SIZE (1M or more: 500M, 1G) or of T (30s, 5m, 1h; a\n"
         "number alone is seconds):\n"
         "<name>_0001.<ext>, _0002 ..., each with its report; the stream goes on.\n"
         "A WAV goes on in a new part before 4 GB anyway (32 bit sizes); csv: each part\n"
         "is converted. Sizes in capitals (M, G), times in small letters (s, m, h)",
         "split", "string", "", {}, NONE, NONE, "", false, false,
         "The file in parts of SIZE (1M or more: 500M, 1G) or of a time (30s, 5m, 1h; a number alone is seconds)"},
        {S, S, 0, "tdms_time", {"tdms-time"}, 'T', false, "    --tdms_time",
         "tdms: a column with the time of every sample (8 bytes each);\n"
         "without it the time is in the channel properties and the group Buffers",
         "tdms_time", "flag", "", {}, NONE, NONE, "", false, false, ""},
        {S, S, 'v', "verbose", {}, 'v', false, "-v, --verbose", "report every step and the statistics at the end",
         "verbose", "flag", "", {}, NONE, NONE, "", false, false, ""},

        // ---- dac
        {O, O, 'o', "out_streaming", {"out-streaming"}, 'o', false, "-o, --out_streaming", "the mode", "", "", "", {}, NONE, NONE, "", false, false, ""},
        {O, O, 'h', "hosts", {}, 'h', true, "-h, --hosts=IP[,IP]", kHostsHelp, "hosts", "string", "", {}, NONE, NONE, "", false, false, ""},
        {O, O, 'f', "format", {}, 'f', true, "-f, --format=FORMAT", "tdms, wav or bin (%P --help formats)",
         "dac_format", "enum", "", {"tdms", "wav", "bin"}, NONE, NONE, "", true, false, "The format of the file to play"},
        {O, O, 'd', "data", {}, 'd', true, "-d, --data=FILE", "the file to play", "data", "path", "", {}, NONE, NONE, "", true, false, ""},
        {O, O, 'r', "repeat", {}, 'r', true, "-r, --repeat=N", kRepeatHelp,
         "repeat", "string", "", {}, NONE, NONE, "1", false, false, "How many times the file plays: 1-1000000 or inf"},
        {O, O, 'v', "verbose", {}, 'v', false, "-v, --verbose", "report every step", "verbose", "flag", "", {}, NONE, NONE, "", false, false, ""},

        // ---- gpio
        {G, G, 'G', "gpio", {}, 'G', false, "-G, --gpio", "the mode", "", "", "", {}, NONE, NONE, "", false, false, ""},
        {G, G, 'h', "hosts", {}, 'h', true, "-h, --hosts=IP", "the board (default: the first board found)", "hosts", "string", "", {}, NONE, NONE, "", false, false, ""},
        {G, G, 0, "in", {}, 'I', true, "    --in=FILE",
         "record the input: bin (the BIN stream file), csv (a row where the lines\n"
         "change) or vcd (a value change dump for a waveform viewer)",
         "in", "path", "", {}, NONE, NONE, "", false, false, ""},
        {G, G, 'f', "format", {}, 'f', true, "-f, --format=FORMAT", "the format of --in, else its extension",
         "gpio_format", "enum", "", {"bin", "csv", "vcd"}, NONE, NONE, "", false, false, ""},
        {G, G, 'l', "limit", {}, 'l', true, "-l, --limit=SAMPLES", "stop the input after this many samples (taken at a buffer)",
         "limit", "uint", "samples", {}, 1, 18446744073709551615.0, "", false, false, ""},
        {G, G, 't', "timeout", {}, 't', true, "-t, --timeout=MSEC", "stop after this time, milliseconds or 10s, 2m (default: until Ctrl+C)",
         "timeout", "duration", "ms", {}, 1, 268435455, "", false, false, ""},
        {G, G, 0, "out", {}, 'O', true, "    --out=FILE", "play a BIN stream file: a GPIO recording or GPIO output words",
         "out", "path", "", {}, NONE, NONE, "", false, false, ""},
        {G, G, 'r', "repeat", {}, 'r', true, "-r, --repeat=N", kRepeatHelp, "repeat", "string", "", {}, NONE, NONE, "1", false, false, ""},
        {G, G, 0, "gaps", {}, 'P', false, "    --gaps",
         "play the samples a recording lost or waited for a trigger (the lines\n"
         "hold their level), so that it plays in its own time",
         "gaps", "flag", "", {}, NONE, NONE, "", false, false, ""},
        {G, G, 'v', "verbose", {}, 'v', false, "-v, --verbose", "report every step", "verbose", "flag", "", {}, NONE, NONE, "", false, false, ""},
    };
    // clang-format on
    return r;
}

auto getoptFor(unsigned mode) -> const Getopt& {
    static std::map<unsigned, Getopt> cache;
    auto it = cache.find(mode);
    if (it != cache.end()) {
        return it->second;
    }
    Getopt g;
    g.shortOptions = ":";
    std::set<std::string> longs;
    std::set<char> shorts;
    for (const auto& row : rows()) {
        if ((row.modes & mode) == 0) {
            continue;
        }
        if (row.shortName && shorts.insert(row.shortName).second) {
            g.shortOptions += row.shortName;
            if (row.hasArg) {
                g.shortOptions += ':';
            }
        }
        std::vector<const char*> names;
        if (row.longName) {
            names.push_back(row.longName);
        }
        names.insert(names.end(), row.longAliases.begin(), row.longAliases.end());
        for (const char* n : names) {
            if (longs.insert(n).second) {
                g.longOptions.push_back(option{n, row.hasArg ? required_argument : no_argument, nullptr, row.code});
            }
        }
    }
    g.longOptions.push_back(option{nullptr, 0, nullptr, 0});
    return cache.emplace(mode, std::move(g)).first->second;
}

auto optionLines(const std::string& section) -> std::string {
    unsigned bit = 0;
    for (const auto& m : modes()) {
        if (section == m.name) {
            bit = m.bit;
        }
    }
    if (!section.empty() && bit == 0) {
        return "";
    }
    std::string out;
    for (const auto& row : rows()) {
        const bool shown = bit == 0 ? row.listed == OVERVIEW && (row.modes == 0 || row.modes == ALL_MODES || row.code == 'J') : (row.listed & bit) != 0;
        if (!shown) {
            continue;
        }
        std::string left = std::string("  ") + row.left;
        left += left.size() < 24 ? std::string(24 - left.size(), ' ') : std::string(" ");
        std::istringstream lines(row.help);
        std::string line;
        bool first = true;
        while (std::getline(lines, line)) {
            out += (first ? left : std::string(24, ' ')) + line + "\n";
            first = false;
        }
    }
    return out;
}

namespace {

// The group of an option in --describe: its mode, or "Common" for an option of several modes.
auto groupOf(const std::string& option, const std::map<std::string, std::vector<std::string>>& ofMode) -> std::string {
    static const std::map<std::string, std::string> titles = {{"detect", "Detect (-d)"}, {"config", "Config (-c)"}, {"remote", "Remote (-r)"},
                                                              {"stream", "Stream (-s)"}, {"dac", "DAC (-o)"},       {"gpio", "GPIO (-G)"}};
    std::string group;
    int count = 0;
    for (const auto& [mode, list] : ofMode) {
        if (std::find(list.begin(), list.end(), option) != list.end()) {
            group = titles.count(mode) != 0 ? titles.at(mode) : mode;
            ++count;
        }
    }
    return count == 1 ? group : "Common";
}

}  // namespace

auto describe(const std::string& version, const std::string& revision) -> rp::cli::Json {
    using rp::cli::Json;
    Json d = Json::object();
    d["schema"] = "rp-cli-describe/1";
    d["tool"] = "rpsa_client";
    d["version"] = version;
    d["revision"] = revision;
    d["summary"] = "Red Pitaya streaming client: finds the boards, sets them up, streams their ADC to files here, a file to their DAC, "
                   "the GPIO input to a file and a file to the GPIO output.";
    d["description"] =
        "The first option is the mode (one of the actions). It runs on the host (Linux, Windows) and talks to the streaming server of "
        "the boards over the network (ports 18900-18905, broadcast on 18902). --json writes events as JSON Lines on stdout: start, "
        "progress (every second), part, error, done, board, summary, exit (always the last, with the exit code). The settings of the "
        "boards: --help keys.";
    d["model"] = Json();
    // the options: one per name, in the order of the table
    std::vector<std::string> order;
    std::map<std::string, Json> options;
    std::map<std::string, std::vector<std::string>> ofMode;
    for (const auto& row : rows()) {
        if (row.name == nullptr || *row.name == '\0' || row.modes == 0) {
            continue;
        }
        for (const auto& m : modes()) {
            if (row.modes & m.bit) {
                auto& list = ofMode[m.name];
                if (std::find(list.begin(), list.end(), row.name) == list.end()) {
                    list.push_back(row.name);
                }
            }
        }
        auto it = options.find(row.name);
        if (it == options.end()) {
            order.push_back(row.name);
            Json o = Json::object();
            o["name"] = row.name;
            o["forms"] = Json::array();
            o["type"] = row.type;
            o["unit"] = *row.unit ? Json(row.unit) : Json();
            o["minimum"] = std::isnan(row.minimum) ? Json() : Json(row.minimum);
            o["maximum"] = std::isnan(row.maximum) ? Json() : Json(row.maximum);
            Json choices = Json();
            if (!row.choices.empty()) {
                choices = Json::array();
                for (const char* c : row.choices) {
                    choices.pushBack(c);
                }
            }
            o["enum"] = choices;
            o["default"] = *row.def ? Json(row.def) : Json();
            o["required"] = row.required;
            o["repeatable"] = row.repeatable;
            o["positional"] = Json();
            o["attached_value"] = false;
            o["kind"] = "read";
            o["group"] = Json();  // below, when the modes of every option are known
            o["standard"] = row.code == 'q' || row.code == 'J';
            std::string help = *row.describeHelp ? row.describeHelp : row.help;
            for (auto& ch : help) {
                ch = ch == '\n' ? ' ' : ch;
            }
            o["help"] = help;
            o["deprecated"] = Json();
            o["requires"] = Json::array();
            o["conflicts"] = Json::array();
            o["infinite"] = false;
            it = options.emplace(row.name, std::move(o)).first;
        }
        auto& forms = it->second["forms"];
        const auto addForm = [&](const std::string& f) {
            for (size_t i = 0; i < forms.size(); ++i) {
                if (forms.at(i).asString() == f) {
                    return;
                }
            }
            forms.pushBack(f);
        };
        if (row.shortName) {
            addForm(std::string("-") + row.shortName);
        }
        if (row.longName) {
            addForm(std::string("--") + row.longName);
        }
        for (const char* a : row.longAliases) {
            addForm(std::string("--") + a);
        }
    }
    Json actions = Json::array();
    for (const auto& m : modes()) {
        Json a = Json::object();
        a["name"] = m.name;
        Json forms = Json::array();
        forms.pushBack(std::string("-") + m.key);
        forms.pushBack(std::string("--") + m.longKey);
        for (const char* al : m.longAliases) {
            forms.pushBack(std::string("--") + al);
        }
        a["forms"] = forms;
        a["kind"] = m.bit == CONFIG || m.bit == REMOTE ? "configure" : "read";
        a["default"] = false;
        a["help"] = m.help;
        a["args"] = Json::array();
        Json opts = Json::array();
        for (const auto& n : ofMode[m.name]) {
            opts.pushBack(n);
        }
        a["options"] = opts;
        a["deprecated"] = Json();
        actions.pushBack(std::move(a));
    }
    d["actions"] = std::move(actions);
    Json list = Json::array();
    for (const auto& n : order) {
        list.pushBack(options.at(n));
        list.element(list.size() - 1)["group"] = groupOf(n, ofMode);
    }
    // the standard options of the rp-cli tools the client has too
    const auto standard = [&](const char* name, std::vector<const char*> forms, const char* help) {
        Json o = Json::object();
        o["name"] = name;
        Json f = Json::array();
        for (const char* x : forms) {
            f.pushBack(x);
        }
        o["forms"] = f;
        o["type"] = "flag";
        for (const char* k : {"unit", "minimum", "maximum", "enum", "default", "positional", "group", "deprecated"}) {
            o[k] = Json();
        }
        o["required"] = false;
        o["repeatable"] = false;
        o["attached_value"] = false;
        o["kind"] = "read";
        o["standard"] = true;
        o["help"] = help;
        o["requires"] = Json::array();
        o["conflicts"] = Json::array();
        o["infinite"] = false;
        list.pushBack(std::move(o));
    };
    standard("help", {"--help", "-?"}, "This help; --help MODE, --help keys [TEXT], --help formats, --help examples");
    standard("version", {"--version"}, "The version of the client");
    standard("describe", {"--describe"}, "This description as JSON");
    d["options"] = std::move(list);
    d["result_fields"] = Json::array();
    Json codes = Json::array();
    const auto code = [&](int c, const char* name, const char* remedy) {
        Json e = Json::object();
        e["code"] = c;
        e["name"] = name;
        e["remedy"] = remedy ? Json(remedy) : Json();
        codes.pushBack(std::move(e));
    };
    code(0, "OK", nullptr);
    code(1, "E_USAGE", "Fix the command line: rpsa_client --help MODE");
    code(2, "E_NOBOARD", "No board found or connected: check the address, the network and that the streaming server runs on the board");
    code(3, "E_FAILED", "The board refused or the stream failed: see the error message (and the error event of --json)");
    code(130, "E_INTERRUPTED", "Stopped by Ctrl+C or SIGTERM; the files written so far are closed");
    d["exit_codes"] = std::move(codes);
    Json ex = Json::array();
    const auto example = [&](const char* args, const char* help) {
        Json e = Json::object();
        e["args"] = args;
        e["help"] = help;
        e["runnable_on_mock"] = false;
        ex.pushBack(std::move(e));
    };
    example("-d --json", "Find the boards (a board event per board)");
    example("-c -h 192.168.1.10 -i channel_state_1=ON -i adc_decimation=64", "Set two settings of a board");
    example("-s -h 192.168.1.10 -f bin -t 10s --json", "10 s of the ADC into a BIN file here, the events as JSON Lines");
    example("-o -h 192.168.1.10 -f wav -d signal.wav -r inf", "Play a WAV file on the DAC until Ctrl+C");
    example("-r -h 192.168.1.10 -m status", "The recordings on the SD card of a board");
    example("-G -h 192.168.1.10 --in lines.vcd -t 10s", "10 s of the GPIO input as VCD");
    d["examples"] = std::move(ex);
    return d;
}

}  // namespace ClientOptions
