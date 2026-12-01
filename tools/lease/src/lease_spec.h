/**
 * @brief The option table of the lease tool; no librp, so the golden files are made on the host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef LEASE_SPEC_H
#define LEASE_SPEC_H

#include "rp-cli/spec.h"

namespace lease {

using rp::cli::FieldRef;

// The declared fields of the JSON result, per action.
struct LeaseFields {
    struct State {
        FieldRef owner, client, purpose, since, until, active, remainingS;
    };
    FieldRef showLeased;
    State show;
    FieldRef takeToken, takeTakenOver;
    State take;
    FieldRef renewUntil, renewRemainingS;
    FieldRef releaseReleased;
    FieldRef breakBroken, breakReason;
};

struct LeaseTool {
    rp::cli::ToolSpec spec;
    LeaseFields fields;
};

auto makeLease() -> LeaseTool;

}  // namespace lease

#endif  // LEASE_SPEC_H
