/**
 * @brief Helpers to run a tool body inside a unit test.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/testing.h"

#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace rp::cli::testing {

namespace {

struct FileCloser {
    auto operator()(std::FILE* file) const -> void {
        if (file != nullptr) {
            std::fclose(file);
        }
    }
};
using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

auto readAll(std::FILE* file) -> std::string {
    std::fflush(file);
    std::rewind(file);
    std::string text;
    char buffer[4096];
    size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof(buffer), file)) > 0) {
        text.append(buffer, n);
    }
    return text;
}

#ifndef _WIN32
// Points fd 1 and 2 to the given files for its lifetime and restores them afterwards, also when the
// body throws.
class FdRedirect {
   public:
    FdRedirect(std::FILE* out, std::FILE* err) {
        flushAll();
        m_savedOut = ::dup(1);
        m_savedErr = ::dup(2);
        if (m_savedOut < 0 || m_savedErr < 0 || ::dup2(::fileno(out), 1) < 0 || ::dup2(::fileno(err), 2) < 0) {
            restore();
            throw std::runtime_error("runInProcess: cannot redirect stdout/stderr");
        }
    }
    ~FdRedirect() { restore(); }
    FdRedirect(const FdRedirect&) = delete;
    auto operator=(const FdRedirect&) -> FdRedirect& = delete;

   private:
    static auto flushAll() -> void {
        std::cout.flush();
        std::cerr.flush();
        std::fflush(stdout);
        std::fflush(stderr);
    }
    auto restore() -> void {
        flushAll();
        if (m_savedOut >= 0) {
            ::dup2(m_savedOut, 1);
            ::close(m_savedOut);
            m_savedOut = -1;
        }
        if (m_savedErr >= 0) {
            ::dup2(m_savedErr, 2);
            ::close(m_savedErr);
            m_savedErr = -1;
        }
    }

    int m_savedOut = -1;
    int m_savedErr = -1;
};
#endif

}  // namespace

auto runInProcess(const std::string& tool, const std::vector<std::string>& args, const Body& body) -> RunResult {
    FilePtr out(std::tmpfile());
    FilePtr err(std::tmpfile());
    if (!out || !err) {
        throw std::runtime_error("runInProcess: tmpfile() failed");
    }

    // argv must be writable: run() compacts it in place.
    std::vector<std::string> storage;
    storage.reserve(args.size() + 1);
    storage.push_back(tool);
    storage.insert(storage.end(), args.begin(), args.end());
    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (auto& s : storage) {
        argv.push_back(s.data());
    }
    argv.push_back(nullptr);

    RunResult result;
    {
#ifndef _WIN32
        FdRedirect redirect(out.get(), err.get());
        result.exitCode = detail::runWithStreams(tool, static_cast<int>(storage.size()), argv.data(), body, stdout, stderr);
#else
        // no descriptor redirection: only what goes through Output is captured
        result.exitCode = detail::runWithStreams(tool, static_cast<int>(storage.size()), argv.data(), body, out.get(), err.get());
#endif
    }
    result.out = readAll(out.get());
    result.err = readAll(err.get());
    return result;
}

}  // namespace rp::cli::testing
