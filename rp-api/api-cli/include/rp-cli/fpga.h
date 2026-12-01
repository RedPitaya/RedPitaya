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
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_FPGA_H
#define RP_CLI_FPGA_H

#include <cstdint>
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
};

// One holder: kind "web_app", "service", "fpga_image" (later "tool", "lease"), a message that
// names it, what to do, and the same for programs.
struct Holder {
    std::string kind;
    std::string message;
    std::string remedy;
    Json details = Json::object();
};

auto readFpgaState(const std::string& root = "/") -> FpgaState;
// Everything that stands between `tool` and the image `needed`, the most important first: a web
// application, the servers, then the image itself (another one or none).
auto fpgaHolders(const FpgaState& state, std::string_view needed, std::string_view tool) -> std::vector<Holder>;
// E_BUSY with the first holder (details: its own, "holders": all, "image", "needed"); a custom
// image made from `needed` passes with a warning on `out`. Returns the state it checked.
auto requireFpga(std::string_view needed, std::string_view tool, Output* out = nullptr, const std::string& root = "/") -> FpgaState;
// {"image", "base", "custom", "applied", "md5", "loaded_at", "web_app": {"id","title","since"}|null,
//  "scpi", "streaming"}; null for what is not known.
auto fpgaStateJson(const FpgaState& state) -> Json;

namespace detail {
// The ports in state LISTEN of a /proc/net/tcp or tcp6 text.
auto listeningPorts(const std::string& procNetTcp) -> std::vector<uint16_t>;
}  // namespace detail

}  // namespace rp::cli::board

#endif  // RP_CLI_FPGA_H
