/**
 * @brief calib: the calibration of the fast ADC and DAC in the EEPROM.
 *
 * The old forms (no argument starting with "--": calib -r, -rv, -wnm, -inf, -h, ...) run the old
 * code unchanged (legacy.cpp); the factory scripts depend on their output and exit codes. The new
 * form (--json, --describe, --read, --write --yes, ...) runs on rp-cli.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <string>
#include <vector>

#include "calib_body.h"
#include "calib_spec.h"
#include "legacy.h"
#include "rp-cli/board.h"
#include "rp-cli/run.h"

namespace calibtool {

auto forkLegacyRunner() -> LegacyRunner {
    return [](const std::vector<std::string>& args, bool stdoutToStderr) -> int {
        std::fflush(stdout);
        std::fflush(stderr);
        const pid_t pid = fork();
        if (pid < 0) {
            return 255;
        }
        if (pid == 0) {
            if (stdoutToStderr) {
                dup2(STDERR_FILENO, STDOUT_FILENO);
            }
            std::vector<std::string> words = {"calib"};
            words.insert(words.end(), args.begin(), args.end());
            std::vector<char*> argv;
            for (auto& w : words) {
                argv.push_back(w.data());
            }
            argv.push_back(nullptr);
            const int code = legacyMain(static_cast<int>(words.size()), argv.data());
            std::fflush(stdout);
            std::fflush(stderr);
            _exit(code & 0xff);
        }
        int status = 0;
        while (waitpid(pid, &status, 0) < 0) {
        }
        if (WIFEXITED(status)) {
            return WEXITSTATUS(status);
        }
        return 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    };
}

}  // namespace calibtool

int main(int argc, char** argv) {
    if (!calibtool::isNewForm(argc, argv)) {
        return legacyMain(argc, argv);
    }
    const auto ctx = rp::cli::board::Context::fromBoard();
    const calibtool::Calib c = calibtool::makeCalib(ctx);
    const calibtool::Env env{calibtool::boardZoneReader(), calibtool::forkLegacyRunner(), {}};
    return rp::cli::run(c.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return calibtool::run(c, ctx, env, values, out); });
}
