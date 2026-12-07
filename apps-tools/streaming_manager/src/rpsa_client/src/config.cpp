#include "config.h"
#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include "json_events.h"
#include "logger_lib/file_logger.h"

#ifdef _WIN32
#include <dir.h>
#else
#include <sys/stat.h>
#endif

std::mutex g_mutex;
std::atomic<bool> g_exit_flag;

auto sleepMs(int ms) -> void {
#ifdef _WIN32
    usleep(ms * 1000);
#else
    usleep(1000 * ms);
#endif  // _WIN32
}

std::atomic<int> g_replyTimeoutMs(10000);

auto setReplyTimeout(int ms) -> void {
    g_replyTimeoutMs = ms;
}

auto replyTimeout() -> int {
    return g_replyTimeoutMs;
}

auto waitAnswers(std::atomic<int>& counter, const std::function<bool()>& stopped, const char* what) -> bool {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(g_replyTimeoutMs.load());
    while (counter > 0) {
        sleepMs(20);
        if (stopped())
            return false;
        if (std::chrono::steady_clock::now() > end) {
            aprintf(stderr, "%s [ERROR] No answer to %s within %.1f s (--reply-timeout)\n", getTS(": ").c_str(), what, g_replyTimeoutMs / 1000.0);
            return false;
        }
    }
    return true;
}

auto createDirConfig(const std::string dir) -> bool {
#ifdef _WIN32
    mkdir(dir.c_str());
#else
    mkdir(dir.c_str(), 0777);
#endif

    return true;
}

auto createDirTreeConfig(const std::string full_path) -> bool {
    char ch = '/';
#ifdef _WIN32
    ch = '\\';
#endif

    size_t pos = 0;
    bool ret_val = true;

    while (ret_val == true && pos != std::string::npos) {
        pos = full_path.find(ch, pos + 1);
        ret_val = createDirConfig(full_path.substr(0, pos));
    }

    return ret_val;
}

// --json: what -c did with a board, one event each (stdout is the events then)
static auto emitSetting(const std::string& host, const std::string& name, const std::string& value, bool write, bool ok, bool saved,
                        const std::string& message = "") -> void {
    if (!jsonev::on())
        return;
    Json::Value e;
    e["host"] = host;
    e["name"] = name;
    e["value"] = value;
    e["write"] = write;
    e["ok"] = ok;
    e["saved"] = saved;
    jsonev::emit("setting", e);
    if (!ok) {
        Json::Value er;
        er["host"] = host;
        er["message"] = message;
        jsonev::emit("error", er);
    }
}

static auto emitSet(const std::string& host, bool ok, bool saved, const std::string& message = "") -> void {
    if (!jsonev::on())
        return;
    Json::Value e;
    e["host"] = host;
    e["ok"] = ok;
    e["saved"] = saved;
    jsonev::emit("set", e);
    if (!ok) {
        Json::Value er;
        er["host"] = host;
        er["message"] = message;
        jsonev::emit("error", er);
    }
}

auto connectConfigServer(std::shared_ptr<ClientNetConfigManager> cl, ClientOpt::Options& option) -> bool {
    std::list<std::string> connected_hosts;
    std::atomic<int> connect_counter;
    g_exit_flag = false;

    cl->serverConnectedNofiy.connect([&](std::string host) {
        const std::lock_guard lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s Connected: %s\n", getTS(": ").c_str(), host.c_str());
        connected_hosts.push_back(host);
        connect_counter--;
    });

    cl->errorNofiy.connect([&](ClientNetConfigManager::Errors errors, std::string host, std::error_code err) {
        const std::lock_guard lock(g_mutex);
        if (errors == ClientNetConfigManager::Errors::SERVER_INTERNAL) {
            aprintf(stderr, "%s Error: %s %s\n", getTS(": ").c_str(), host.c_str(), err.message().c_str());
            connect_counter--;
        }

        if (errors == ClientNetConfigManager::Errors::CONNECT_TIMEOUT) {
            if (option.verbous)
                aprintf(stderr, "%s Connect timeout: %s\n", getTS(": ").c_str(), host.c_str());
            connect_counter--;
        }
    });

    connect_counter = option.hosts.size();
    cl->connectToServers(option.hosts, NET_CONFIG_PORT);
    if (!waitAnswers(connect_counter, [] { return g_exit_flag.load(); }, "the connection")) {
        cl->removeHadlers();
        return false;
    }
    cl->removeHadlers();
    for (auto& host : option.hosts) {
        if (std::find(connected_hosts.begin(), connected_hosts.end(), host) == connected_hosts.end())
            aprintf(stderr, "%s [ERROR] Can't connect to %s (is streaming running on the board?)\n", getTS(": ").c_str(), host.c_str());
    }
    return connected_hosts.size() == option.hosts.size();
}

auto getConfig(std::shared_ptr<ClientNetConfigManager> cl, ClientOpt::Options& option) -> bool {
    std::atomic<int> get_counter;
    cl->getNewSettingsNofiy.connect([&](std::string host) {
        const std::lock_guard lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s Get settings from: %s\n", getTS(": ").c_str(), host.c_str());
        CStreamSettings* s = cl->getLocalSettingsOfHost(host);
        if (option.conf_get == ClientOpt::ConfGet::VERBOUS_JSON || option.conf_get == ClientOpt::ConfGet::VERBOUS_JSON_DATA) {
            auto str = s->toJson();
            if (option.conf_get == ClientOpt::ConfGet::VERBOUS_JSON) {
                aprintf(stdout, "\n===============================\n");
                aprintf(stdout, "CONFIGURATION %s \n", host.c_str());
            }
            std::cout << str;
            if (option.conf_get == ClientOpt::ConfGet::VERBOUS_JSON) {
                aprintf(stdout, "\n===============================\n");
            } else {
                aprintf(stdout, "\n");
            }
        }
        if (option.conf_get == ClientOpt::ConfGet::VERBOUS) {
            auto str = s->toString();
            aprintf(stdout, "\n========================================================\n");
            aprintf(stdout, "Host:\t\t\t%s\n", host.c_str());
            aprintf(stdout, "%s", str.c_str());
            aprintf(stdout, "\n========================================================\n");
        }
        if (option.conf_get == ClientOpt::ConfGet::FILE) {
            createDirTreeConfig("configs");
            std::string file = "configs/config_" + host + ".json";
            if (option.verbous)
                aprintf(stdout, "%s Save configuration from %s to %s\n", getTS(": ").c_str(), host.c_str(), file.c_str());
            s->writeToFile(file);
            if (jsonev::on()) {
                Json::Value e;
                e["host"] = host;
                e["file"] = file;
                jsonev::emit("settings", e);
            }
        } else if (jsonev::on()) {
            // every setting of the board, as the board keeps them
            Json::Value e;
            e["host"] = host;
            Json::Value settings;
            Json::CharReaderBuilder b;
            std::string errs;
            const std::string text = s->toJson();
            std::unique_ptr<Json::CharReader> reader(b.newCharReader());
            if (reader->parse(text.data(), text.data() + text.size(), &settings, &errs))
                e["settings"] = settings;
            jsonev::emit("settings", e);
        }
        get_counter--;
    });

    cl->errorNofiy.connect([&](ClientNetConfigManager::Errors errors, std::string host, std::error_code err) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (errors == ClientNetConfigManager::Errors::SERVER_INTERNAL) {
            aprintf(stderr, "%s Error: %s %s\n", getTS(": ").c_str(), host.c_str(), err.message().c_str());
            get_counter--;
        }

        if (errors == ClientNetConfigManager::Errors::CANNT_SET_DATA_TO_CONFIG) {
            if (option.verbous)
                aprintf(stderr, "%s Error get settings from: %s\n", getTS(": ").c_str(), host.c_str());
            get_counter--;
        }
    });

    auto connected_hosts = cl->getHosts();

    get_counter = connected_hosts.size();
    for (auto& host : connected_hosts) {
        if (option.verbous)
            aprintf(stdout, "%s Send configuration request: %s\n", getTS(": ").c_str(), host.c_str());
        if (!cl->requestConfig(host)) {
            get_counter--;
        }
    }
    if (!waitAnswers(get_counter, [] { return g_exit_flag.load(); }, "the request of the settings")) {
        cl->removeHadlers();
        return false;
    }
    cl->removeHadlers();
    return true;
}

auto getConfigItem(std::shared_ptr<ClientNetConfigManager> cl, ClientOpt::Options& option) -> bool {
    std::atomic<int> get_counter;
    cl->getNewSettingsItemNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s Get settings from: %s\n", getTS(": ").c_str(), host.c_str());
        CStreamSettings* s = cl->getLocalSettingsOfHost(host);
        auto str = s->getValue(option.config_item_name);

        if (option.verbous) {
            aprintf(stdout, "\n========================================================\n");
            aprintf(stdout, "Host:\t\t\t%s\n", host.c_str());
            aprintf(stdout, "%s=%s", option.config_item_name.c_str(), str.c_str());
            aprintf(stdout, "\n========================================================\n");
        } else if (option.config_items.size() > 1) {
            // several -i: which value is which
            aprintf(stdout, "%s%s=%s\n", cl->getHosts().size() > 1 ? (host + " ").c_str() : "", option.config_item_name.c_str(), str.c_str());
        } else {
            aprintf(stdout, "%s\n", str.c_str());
        }

        if (option.config_item_write) {
            createDirTreeConfig("configs");
            std::string file = "configs/config_" + host + ".json";
            if (option.verbous)
                aprintf(stdout, "%s Save configuration from %s to %s\n", getTS(": ").c_str(), host.c_str(), file.c_str());
            s->writeToFile(file);
        }
        emitSetting(host, option.config_item_name, str, false, true, option.config_item_write);
        get_counter--;
    });

    cl->errorNofiy.connect([&](ClientNetConfigManager::Errors errors, std::string host, std::error_code err) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (errors == ClientNetConfigManager::Errors::SERVER_INTERNAL) {
            aprintf(stderr, "%s Error: %s %s\n", getTS(": ").c_str(), host.c_str(), err.message().c_str());
            get_counter--;
        }

        if (errors == ClientNetConfigManager::Errors::CANNT_SET_DATA_TO_CONFIG) {
            if (option.verbous)
                aprintf(stderr, "%s Error get settings from: %s\n", getTS(": ").c_str(), host.c_str());
            get_counter--;
        }
    });

    auto connected_hosts = cl->getHosts();

    get_counter = connected_hosts.size();
    for (auto& host : connected_hosts) {
        if (option.verbous)
            aprintf(stdout, "%s Send configuration request: %s\n", getTS(": ").c_str(), host.c_str());
        if (!cl->requestConfigVariable(host, option.config_item_name)) {
            get_counter--;
        }
    }
    if (!waitAnswers(get_counter, [] { return g_exit_flag.load(); }, "the request of the setting")) {
        cl->removeHadlers();
        return false;
    }
    cl->removeHadlers();
    return true;
}

auto setConfig(std::shared_ptr<ClientNetConfigManager> cl, ClientOpt::Options& option) -> bool {
    std::atomic<int> set_counter;
    std::atomic<bool> refused{false};  // a board refused or did not take it
    cl->successSendConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SET: %s [OK]\n", getTS(": ").c_str(), host.c_str());
        if (option.conf_set == ClientOpt::ConfSet::FILE) {
            if (option.verbous)
                aprintf(stdout, "%s Send configuration save command to: %s\n", getTS(": ").c_str(), host.c_str());
            cl->sendSaveToFile(host);
        } else {
            emitSet(host, true, false);
            set_counter--;
        }
    });

    cl->failSendConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SET: %s [FAIL]\n", getTS(": ").c_str(), host.c_str());
        aprintf(stderr, "%s [ERROR] %s refused the settings of the file\n", getTS(": ").c_str(), host.c_str());
        emitSet(host, false, false, host + " refused the settings of the file");
        refused = true;
        set_counter--;
    });

    cl->successSaveConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SAVE TO FILE: %s [OK]\n", getTS(": ").c_str(), host.c_str());
        emitSet(host, true, true);
        set_counter--;
    });

    cl->failSaveConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SAVE TO FILE: %s [FAIL]\n", getTS(": ").c_str(), host.c_str());
        aprintf(stderr, "%s [ERROR] %s could not save the settings in its config file\n", getTS(": ").c_str(), host.c_str());
        emitSet(host, false, false, host + " could not save the settings in its config file");
        refused = true;
        set_counter--;
    });

    cl->errorNofiy.connect([&](ClientNetConfigManager::Errors errors, std::string host, std::error_code err) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (errors == ClientNetConfigManager::Errors::SERVER_INTERNAL) {
            aprintf(stderr, "%s Error: %s %s\n", getTS(": ").c_str(), host.c_str(), err.message().c_str());
            refused = true;
            set_counter--;
        }

        if (errors == ClientNetConfigManager::Errors::ERROR_SEND_CONFIG) {
            if (option.verbous)
                aprintf(stderr, "%s Error send configuration: %s %s\n", getTS(": ").c_str(), host.c_str(), err.message().c_str());
            refused = true;
            set_counter--;
        }
    });

    auto file = option.conf_file == "" ? "config.json" : option.conf_file;
    if (cl->readFromFile(file)) {
        auto connected_hosts = cl->getHosts();
        set_counter = connected_hosts.size();
        for (auto& host : connected_hosts) {
            if (option.verbous)
                aprintf(stdout, "%s Send configuration to: %s\n", getTS(": ").c_str(), host.c_str());
            if (!cl->sendConfig(host)) {
                set_counter--;
            }
        }
        if (!waitAnswers(set_counter, [] { return g_exit_flag.load(); }, "the settings sent")) {
            cl->removeHadlers();
            return false;
        }
    } else {
        aprintf(stderr, "%s [ERROR] Can't read the settings file %s\n", getTS(": ").c_str(), file.c_str());
        cl->removeHadlers();
        return false;
    }

    cl->removeHadlers();
    return !refused;
}

auto setConfigItem(std::shared_ptr<ClientNetConfigManager> cl, ClientOpt::Options& option) -> bool {
    std::atomic<int> set_counter;
    std::atomic<bool> refused{false};  // a board refused or did not take it
    cl->successSendConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SET: %s [OK]\n", getTS(": ").c_str(), host.c_str());
        if (option.config_item_write) {
            if (option.verbous)
                aprintf(stdout, "%s Send configuration save command to: %s\n", getTS(": ").c_str(), host.c_str());
            cl->sendSaveToFile(host);
        } else {
            emitSetting(host, option.config_item_name, option.config_item_value, true, true, false);
            set_counter--;
        }
    });

    cl->failSendConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SET: %s [FAIL]\n", getTS(": ").c_str(), host.c_str());
        aprintf(stderr, "%s [ERROR] %s refused %s=%s (the values: rpsa_client --help keys %s)\n", getTS(": ").c_str(), host.c_str(), option.config_item_name.c_str(), option.config_item_value.c_str(), option.config_item_name.c_str());
        emitSetting(host, option.config_item_name, option.config_item_value, true, false, false,
                    host + " refused " + option.config_item_name + "=" + option.config_item_value);
        refused = true;
        set_counter--;
    });

    cl->successSaveConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SAVE TO FILE: %s [OK]\n", getTS(": ").c_str(), host.c_str());
        emitSetting(host, option.config_item_name, option.config_item_value, true, true, true);
        set_counter--;
    });

    cl->failSaveConfigNofiy.connect([&](std::string host) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (option.verbous)
            aprintf(stdout, "%s SAVE TO FILE: %s [FAIL]\n", getTS(": ").c_str(), host.c_str());
        aprintf(stderr, "%s [ERROR] %s could not save the settings in its config file\n", getTS(": ").c_str(), host.c_str());
        emitSetting(host, option.config_item_name, option.config_item_value, true, false, false, host + " could not save the settings in its config file");
        refused = true;
        set_counter--;
    });

    cl->errorNofiy.connect([&](ClientNetConfigManager::Errors errors, std::string host, std::error_code err) {
        const std::lock_guard<std::mutex> lock(g_mutex);
        if (errors == ClientNetConfigManager::Errors::SERVER_INTERNAL) {
            aprintf(stderr, "%s Error: %s %s\n", getTS(": ").c_str(), host.c_str(), err.message().c_str());
            refused = true;
            set_counter--;
        }

        if (errors == ClientNetConfigManager::Errors::ERROR_SEND_CONFIG) {
            if (option.verbous)
                aprintf(stderr, "%s Error send configuration: %s %s\n", getTS(": ").c_str(), host.c_str(), err.message().c_str());
            refused = true;
            set_counter--;
        }
    });

    auto connected_hosts = cl->getHosts();
    set_counter = connected_hosts.size();
    for (auto& host : connected_hosts) {
        if (option.verbous)
            aprintf(stdout, "%s Send configuration to: %s\n", getTS(": ").c_str(), host.c_str());
        if (!cl->sendConfigVariable(host, option.config_item_name, option.config_item_value)) {
            set_counter--;
        }
    }
    if (!waitAnswers(set_counter, [] { return g_exit_flag.load(); }, "the setting sent")) {
        cl->removeHadlers();
        return false;
    }

    cl->removeHadlers();
    return !refused;
}

auto startConfig(std::shared_ptr<ClientNetConfigManager> cl, ClientOpt::Options& option) -> bool {
    g_exit_flag = false;

    if (option.conf_get != ClientOpt::ConfGet::NONE) {
        return getConfig(cl, option);
    }

    if (option.conf_set != ClientOpt::ConfSet::NONE) {
        return setConfig(cl, option);
    }

    // the -i in their order over one connection; a refused one does not stop the others, the
    // run fails at the end
    bool ok = !option.config_items.empty();
    for (const auto& item : option.config_items) {
        if (g_exit_flag)
            return false;
        option.config_item_name = item.name;
        option.config_item_value = item.value;
        ok = (item.write ? setConfigItem(cl, option) : getConfigItem(cl, option)) && ok;
    }
    return ok;
}

auto configSIGHandler() -> void {
    g_exit_flag = true;
}
