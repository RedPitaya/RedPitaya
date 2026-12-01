/**
 * @brief The lease of a board (rp-cli-board): one owner at a time, seen by every host.
 *
 * /run/redpitaya/lease (0644, anyone reads it): owner, client, purpose, since, until.
 * /run/redpitaya/lease.token (0600): the owner's secret, 128 random bits in hex.
 * Changes under flock on /run/redpitaya/lease.lock, written through .new + rename. /run is a
 * tmpfs: a reboot ends every lease.
 *
 * The owner gets the token when it takes the lease and passes it to every tool in the environment
 * variable RP_LEASE_TOKEN (an MCP server sets it on each command). A tool that drives the FPGA
 * (requireFpga) gets E_BUSY under a lease that is not its own; reading tools are not stopped.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_LEASE_H
#define RP_CLI_LEASE_H

#include <cstdint>
#include <optional>
#include <string>

#include "rp-cli/fpga.h"

namespace rp::cli::board {

inline constexpr const char* kLeaseTokenEnv = "RP_LEASE_TOKEN";
inline constexpr int64_t kLeaseMaxTtl = 24 * 3600;

// The lease on file, active or expired; nullopt if there is none.
auto readLease(const std::string& root = "/") -> std::optional<LeaseInfo>;
// Is `token` the token of the lease on file (also an expired one)?
auto isLeaseToken(const std::string& token, const std::string& root = "/") -> bool;
// The token of this process: $RP_LEASE_TOKEN or "".
auto callerLeaseToken() -> std::string;

struct LeaseTaken {
    LeaseInfo lease;
    std::string token;
    std::optional<LeaseInfo> takenOver;  // an expired lease of another owner it replaced
};

// Takes the lease. Another owner's active lease: E_BUSY. The caller's own lease (its token):
// renewed with the new values. An expired lease of another owner: replaced, in takenOver.
// ttl: 1 .. kLeaseMaxTtl seconds, else E_RANGE.
auto takeLease(const std::string& owner, const std::string& client, const std::string& purpose, int64_t ttl, const std::string& callerToken,
               const std::string& root = "/", int64_t now = 0) -> LeaseTaken;
// Extends the caller's lease (also an expired one nobody took): until = now + ttl. No lease or
// another owner's: E_BUSY / E_PARAM.
auto renewLease(int64_t ttl, const std::string& callerToken, const std::string& root = "/", int64_t now = 0) -> LeaseInfo;
// Ends the caller's lease; false if there was none. Another owner's: E_PARAM (use breakLease).
auto releaseLease(const std::string& callerToken, const std::string& root = "/") -> bool;
// Ends any lease; returns what it ended. Logged to syslog with the reason.
auto breakLease(const std::string& reason, const std::string& root = "/") -> std::optional<LeaseInfo>;

// A lease as the holder of E_BUSY: who, until when, for what; the remedy.
auto leaseAsHolder(const LeaseInfo& lease, int64_t now = 0) -> Holder;
// The lease as a holder for E_BUSY, if there is an active one and `callerToken` is not its token.
auto leaseHolder(const std::string& callerToken, const std::string& root = "/", int64_t now = 0) -> std::optional<Holder>;
// {"owner", "client", "purpose", "since", "until", "active", "remaining_s"}
auto leaseJson(const LeaseInfo& lease, int64_t now = 0) -> Json;

}  // namespace rp::cli::board

#endif  // RP_CLI_LEASE_H
