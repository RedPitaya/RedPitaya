#include "json_events.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <ctime>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#define DUP _dup
#define DUP2 _dup2
#define FDOPEN _fdopen
#define FILENO _fileno
#else
#include <unistd.h>
#define DUP dup
#define DUP2 dup2
#define FDOPEN fdopen
#define FILENO fileno
#endif

namespace {
std::mutex g_mtx;
FILE* g_out = nullptr;  // the stdout of the process
int g_errors = 0;
// the summary of the run: the done events of the boards (and the boards -d found)
Json::Value g_summary = [] {
    Json::Value s(Json::objectValue);
    s["boards"] = 0;
    s["hosts"] = 0;
    s["ok_hosts"] = 0;
    s["failed_hosts"] = 0;
    s["seconds"] = 0.0;
    s["samples"] = Json::UInt64(0);
    s["bytes"] = Json::UInt64(0);
    s["lost_board"] = Json::UInt64(0);
    s["lost_file"] = Json::UInt64(0);
    s["files"] = Json::Value(Json::arrayValue);
    return s;
}();

auto addToSummary(const std::string& event, const Json::Value& f) -> void {
    if (event == "board") {
        g_summary["boards"] = g_summary["boards"].asInt() + 1;
        return;
    }
    if (event != "done")
        return;
    g_summary["hosts"] = g_summary["hosts"].asInt() + 1;
    const bool ok = f.isMember("ok") ? f["ok"].asBool() : true;
    g_summary[ok ? "ok_hosts" : "failed_hosts"] = g_summary[ok ? "ok_hosts" : "failed_hosts"].asInt() + 1;
    if (f.isMember("seconds") && f["seconds"].isNumeric())
        g_summary["seconds"] = std::max(g_summary["seconds"].asDouble(), f["seconds"].asDouble());
    for (const char* k : {"samples", "bytes", "lost_board", "lost_file"})
        if (f.isMember(k) && f[k].isNumeric())
            g_summary[k] = Json::UInt64(g_summary[k].asUInt64() + f[k].asUInt64());
    for (const char* k : {"files", "csv"})
        if (f.isMember(k) && f[k].isArray())
            for (const auto& x : f[k])
                g_summary["files"].append(x);
    if (f.isMember("file") && f["file"].isString() && !f["file"].asString().empty())
        g_summary["files"].append(f["file"]);
}

#ifdef _WIN32
// the strings of the client (file names, paths) are in the ANSI code page on Windows; JSON is UTF-8
auto utf8(const std::string& a) -> std::string {
    if (a.empty())
        return a;
    const int wn = MultiByteToWideChar(CP_ACP, 0, a.data(), static_cast<int>(a.size()), nullptr, 0);
    if (wn <= 0)
        return a;
    std::wstring w(wn, L'\0');
    MultiByteToWideChar(CP_ACP, 0, a.data(), static_cast<int>(a.size()), w.data(), wn);
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), wn, nullptr, 0, nullptr, nullptr);
    if (n <= 0)
        return a;
    std::string u(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), wn, u.data(), n, nullptr, nullptr);
    return u;
}
auto toUtf8(Json::Value& v) -> void {
    if (v.isString())
        v = utf8(v.asString());
    else if (v.isArray())
        for (auto& x : v)
            toUtf8(x);
    else if (v.isObject())
        for (const auto& k : v.getMemberNames())
            toUtf8(v[k]);
}
#else
auto toUtf8(Json::Value&) -> void {}
#endif

auto timeText() -> std::string {
    const auto now = std::chrono::system_clock::now();
    const time_t secs = std::chrono::system_clock::to_time_t(now);
    const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
    struct tm t;
#ifdef _WIN32
    gmtime_s(&t, &secs);
#else
    gmtime_r(&secs, &t);
#endif
    char buf[40];
    const size_t n = strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &t);
    snprintf(buf + n, sizeof(buf) - n, ".%03dZ", ms);
    return buf;
}
}  // namespace

auto jsonev::enable() -> bool {
    const std::lock_guard lock(g_mtx);
    if (g_out)
        return true;
    fflush(stdout);
    const int fd = DUP(FILENO(stdout));
    if (fd < 0)
        return false;
#ifdef _WIN32
    _setmode(fd, _O_BINARY);  // the lines end with \n, as JSON Lines want
#endif
    g_out = FDOPEN(fd, "wb");
    if (!g_out)
        return false;
    // the rest of the client prints to stdout: to stderr from now on
    DUP2(FILENO(stderr), FILENO(stdout));
#ifndef _WIN32
    // a reader that went away (| head, | jq ended) must not end the recording: the events are lost
    signal(SIGPIPE, SIG_IGN);
#endif
    return true;
}

auto jsonev::on() -> bool {
    const std::lock_guard lock(g_mtx);
    return g_out != nullptr;
}

auto jsonev::emit(const std::string& event, Json::Value fields) -> void {
    const std::lock_guard lock(g_mtx);
    if (!g_out)
        return;
    Json::Value o(Json::objectValue);
    o["event"] = event;
    o["time"] = timeText();
    for (const auto& k : fields.getMemberNames())
        o[k] = fields[k];
    toUtf8(o);
    if (event == "error")
        g_errors++;
    addToSummary(event, fields);
    Json::StreamWriterBuilder b;
    b["indentation"] = "";
    b["emitUTF8"] = true;
    const std::string line = Json::writeString(b, o);
    fprintf(g_out, "%s\n", line.c_str());
    fflush(g_out);
}

auto jsonev::errors() -> int {
    const std::lock_guard lock(g_mtx);
    return g_errors;
}

auto jsonev::exitCode(int code) -> int {
    if (code != 0 && errors() == 0) {
        Json::Value e;
        e["message"] = "the run failed: the reason is on stderr";
        emit("error", e);
    }
    // the whole run before the exit: the boards together
    Json::Value s;
    {
        const std::lock_guard lock(g_mtx);
        s = g_summary;
    }
    s["code"] = code;
    s["errors"] = errors();
    emit("summary", s);
    Json::Value f;
    f["code"] = code;
    emit("exit", f);
    return code;
}
