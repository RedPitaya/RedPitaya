#include <signal.h>
#include <sys/types.h>
#include <asio.hpp>
#include <map>

#include "config.h"
#include "config_net_lib/client_net_config_manager.h"
#include "dac_streaming.h"
#include "gpio_client.h"
#include "help.h"
#include "option_table.h"
#include "json_events.h"
#include "logger_lib/file_logger.h"
#include "options.h"
#include "remote.h"
#include "search.h"
#include "streaming.h"
#include "test_helper.h"

const char* g_argv0 = NULL;

std::shared_ptr<ClientNetConfigManager> g_cl;
// a SIGINT or SIGTERM stopped the run: exit code 130 (EXIT_INTERRUPTED)
volatile sig_atomic_t g_signalled = 0;

void sigHandler(int) {
    g_signalled = 1;
    remoteSIGHandler();
    configSIGHandler();
    streamingSIGHandler();
    dac_streamingSIGHandler();
    gpioSIGHandler();
}

void installTermSignalHandler() {
#ifdef _WIN32
    signal(SIGINT, sigHandler);
    signal(SIGTERM, sigHandler);
#else
    struct sigaction action;
    memset(&action, 0, sizeof(struct sigaction));
    action.sa_handler = sigHandler;
    sigaction(SIGTERM, &action, NULL);
    sigaction(SIGINT, &action, NULL);
#endif
}

int main(int argc, char* argv[]) {
    using namespace ClientHelp;
    g_argv0 = argv[0];
    const auto prog = programName(argv[0]);
    auto opt = ClientOpt::parse(argc, argv);

    switch (opt.mode) {
        case ClientOpt::Mode::SHOW_HELP:
            return print(stdout, prog, opt.help_topic, opt.help_filter) ? EXIT_OK : EXIT_USAGE;
        case ClientOpt::Mode::SHOW_VERSION:
            printf("%s %s\n", prog.c_str(), version().c_str());
            return EXIT_OK;
        case ClientOpt::Mode::SHOW_DESCRIBE:
            printf("%s\n", rp::cli::toString(ClientOptions::describe(version(), revision())).c_str());
            return EXIT_OK;
        case ClientOpt::Mode::ERROR_MODE:  // no mode given
            print(stderr, prog, "");
            return EXIT_USAGE;
        case ClientOpt::Mode::ERROR_PARAM:  // the error is told already
            synopsis(stderr, prog, opt.help_topic);
            return EXIT_USAGE;
        default:
            break;
    }

    // --json: the events on stdout, the rest on stderr; no panel, no progress lines
    if (opt.json) {
        if (!jsonev::enable()) {
            aprintf(stderr, "[ERROR] --json: stdout cannot be taken for the events\n");
            return EXIT_FAILED;
        }
        opt.quiet = true;
    }
    auto finish = [](int code) {
        if (g_signalled && code != EXIT_USAGE)
            code = EXIT_INTERRUPTED;
        return jsonev::on() ? jsonev::exitCode(code) : code;
    };

    g_cl = std::make_shared<ClientNetConfigManager>("", false);
    installTermSignalHandler();
    setOptions(opt);
    setReplyTimeout(opt.reply_timeout_ms);

    if (opt.mode == ClientOpt::Mode::SEARCH)
        return finish(startSearch(opt) ? EXIT_OK : EXIT_NO_BOARD);

    if (opt.hosts.size() == 0) {
        auto host = startSearch();
        if (host == "") {
            aprintf(stderr, "[ERROR] No board found: none answered the broadcast in 1 s. Give the board with -h IP\n");
            if (jsonev::on()) {
                Json::Value e;
                e["message"] = "No board found: none answered the broadcast in 1 s";
                jsonev::emit("error", e);
            }
            return finish(EXIT_NO_BOARD);
        }
        opt.hosts.push_back(host);
    }

    if (!connectConfigServer(g_cl, opt)) {
        g_cl = nullptr;
        if (jsonev::on()) {
            Json::Value e;
            e["message"] = "No connection to the configuration port of the board";
            jsonev::emit("error", e);
        }
        return finish(EXIT_NO_BOARD);
    }

    bool ok = true;
    if (opt.mode == ClientOpt::Mode::CONFIG)
        ok = startConfig(g_cl, opt);
    if (opt.mode == ClientOpt::Mode::REMOTE) {
        ok = startRemote(g_cl, opt);
        if (jsonev::on()) {
            // -r: what was done (status gave a status event per board already)
            static const std::map<ClientOpt::RemoteMode, const char*> names = {
                {ClientOpt::RemoteMode::START_WITH_ADC, "start"},   {ClientOpt::RemoteMode::STOP, "stop"},
                {ClientOpt::RemoteMode::START_STOP, "start_stop"}, {ClientOpt::RemoteMode::START_DAC, "start_dac"},
                {ClientOpt::RemoteMode::STOP_DAC, "stop_dac"},     {ClientOpt::RemoteMode::START_STOP_DAC, "start_stop_dac"},
                {ClientOpt::RemoteMode::START_GPIO_IN, "start_gpio_in"}, {ClientOpt::RemoteMode::STOP_GPIO_IN, "stop_gpio_in"},
                {ClientOpt::RemoteMode::START_GPIO_OUT, "start_gpio_out"}, {ClientOpt::RemoteMode::STOP_GPIO_OUT, "stop_gpio_out"},
                {ClientOpt::RemoteMode::WATCH, "watch"},           {ClientOpt::RemoteMode::STATUS, "status"}};
            Json::Value e;
            const auto n = names.find(opt.remote_mode);
            e["command"] = n == names.end() ? "?" : n->second;
            Json::Value hosts(Json::arrayValue);
            for (const auto& h : opt.hosts)
                hosts.append(h);
            e["hosts"] = hosts;
            e["ok"] = ok;
            jsonev::emit("remote", e);
        }
    }
    if (opt.mode == ClientOpt::Mode::STREAMING)
        ok = startStreaming(g_cl, opt);
    if (opt.mode == ClientOpt::Mode::STREAMING_DAC)
        ok = startDACStreaming(g_cl, opt);
    if (opt.mode == ClientOpt::Mode::GPIO)
        ok = startGPIO(g_cl, opt);

    g_cl = nullptr;
    return finish(ok ? EXIT_OK : EXIT_FAILED);
}
