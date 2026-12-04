/**
 * @brief Who holds the FPGA (rp-cli-board): the loaded image, a running web application, the SCPI
 * and streaming servers; E_BUSY that names the holder and how to free the board.
 *
 * A tool that drives the FPGA calls requireFpga() before its first register access:
 *
 *   board::requireFpga("v0.94", "acquire", &out);   // E_BUSY, or a warning for a custom image
 *
 * librp does not check the loaded image: without this a tool writes into the registers of another
 * image (logic, stream_app) without an error.
 *
 * Everything is read from files under `root` ("/" on the board; a directory tree in the tests),
 * no external commands:
 *   tmp/loaded_fpga.inf                      the image overlay.sh loaded ("v0.94", "logic", "v0.94_custom")
 *   configfs/device-tree/overlays/Full/status  "applied"
 *   tmp/update_fpga.txt                      md5 and date of the last overlay.sh
 *   opt/redpitaya/fpga/<model>/<image>/      the images there are
 *   proc/net/tcp, proc/net/tcp6              listening ports: 9002 a web application, 5000 SCPI,
 *                                            18900..18903 streaming
 *   run/redpitaya/web_app                    the running web application (bazaar of this tree)
 *   opt/redpitaya/www/apps/<id>/info/info.json  its title
 *   run/redpitaya/lease, lease.token, lock/   the lease (lease.h) and the subsystem locks (locks.h)
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_FPGA_H
#define RP_CLI_FPGA_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rp-cli/json.h"
#include "rp-cli/output.h"

namespace rp::cli::board {

struct WebApp {
    std::optional<std::string> id;     // "scopegenpro"; nullopt: a build whose bazaar does not say it
    std::optional<std::string> title;  // "Oscilloscope & Generator" (info.json)
    std::optional<int64_t> since;      // unix time of the start
};

// The lease of the board (lease.h): who, why, until when.
struct LeaseInfo {
    std::string owner;    // "alice on host-3"
    std::string client;   // the MCP client, "" if none
    std::string purpose;
    int64_t since = 0;    // unix time
    int64_t until = 0;
};

// One holder: kind "web_app", "service", "tool", "lease", "fpga_image"; a message that names it,
// what to do, and the same for programs.
struct Holder {
    std::string kind;
    std::string message;
    std::string remedy;
    Json details = Json::object();
};

struct FpgaState {
    std::optional<std::string> image;   // as loaded_fpga.inf says it; nullopt: none
    std::optional<std::string> base;    // the image it is made from: "v0.94" for "v0.94_custom"
    bool custom = false;                // a file of the user (overlay.sh <name> <file>)
    bool applied = false;               // the overlay is applied
    std::optional<std::string> md5;     // of the last overlay.sh (not after the load at boot)
    std::optional<std::string> loadedAt;
    std::optional<WebApp> webApp;       // port 9002 listens
    bool scpi = false;                  // the SCPI server listens (5000)
    bool streaming = false;             // the streaming server listens (18900..18903)
    std::optional<LeaseInfo> lease;     // on file, active or expired
    bool leaseIsCallers = false;        // $RP_LEASE_TOKEN is its token
    std::vector<Holder> locks;          // subsystem locks other processes hold (locks.h)
    int64_t now = 0;                    // when it was read
};

auto readFpgaState(const std::string& root = "/") -> FpgaState;
// Everything that stands between `tool` and the image `needed`, the most important first: another
// owner's lease, a web application, the servers, another process holding the whole board (a reset,
// an FPGA load), then the image itself (another one or none). The locks of single subsystems are
// not here: a tool takes its own (SubsystemLock), generate and acquire work side by side.
auto fpgaHolders(const FpgaState& state, std::string_view needed, std::string_view tool) -> std::vector<Holder>;
// E_BUSY with the first holder (details: its own, "holders": all, "image", "needed"); a custom
// image made from `needed` passes with a warning on `out`. Returns the state it checked.
auto requireFpga(std::string_view needed, std::string_view tool, Output* out = nullptr, const std::string& root = "/") -> FpgaState;
// A command run by loadFpga: its exit status (-1: it could not run) and what it printed.
struct CommandResult {
    int status = -1;
    std::string output;
};
using CommandRunner = std::function<CommandResult(const std::vector<std::string>& argv)>;
// Runs argv[0] (a path) with the arguments and waits; stdout and stderr together into `output`.
auto runCommand(const std::vector<std::string>& argv) -> CommandResult;

// Loads `image` with opt/redpitaya/sbin/overlay.sh (the --load-fpga of a tool). Nothing to do when it is
// loaded already (a custom image made from it too). Before the load nothing may hold the board: another
// owner's lease, a web application, the SCPI or streaming server, or any subsystem lock (a tool working
// on the image that goes away); the whole-board lock is held while overlay.sh runs. E_BUSY naming the
// holder (as requireFpga), E_PARAM for a name that is no image, E_HW when overlay.sh fails or the image
// is not loaded after it. `previous` gets the image that was loaded (nullopt if none or nothing was done).
// Returns the state after the load.
auto loadFpga(std::string_view image, std::string_view tool, std::optional<std::string>* previous = nullptr, const std::string& root = "/",
              const CommandRunner& run = runCommand) -> FpgaState;

// {"image", "base", "custom", "applied", "md5", "loaded_at", "web_app": {"id","title","since"}|null,
//  "scpi", "streaming", "lease": {...}|null, "lease_is_yours", "locks": [...]}; null for what is not known.
auto fpgaStateJson(const FpgaState& state) -> Json;

namespace detail {
// The ports in state LISTEN of a /proc/net/tcp or tcp6 text.
auto listeningPorts(const std::string& procNetTcp) -> std::vector<uint16_t>;
}  // namespace detail

}  // namespace rp::cli::board

#endif  // RP_CLI_FPGA_H
