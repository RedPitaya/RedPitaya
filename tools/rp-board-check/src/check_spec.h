/**
 * @brief The option table of rp-board-check; no librp, so the golden files are made on the host.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_BOARD_CHECK_SPEC_H
#define RP_BOARD_CHECK_SPEC_H

#include "rp-cli/spec.h"

namespace boardcheck {

using rp::cli::FieldRef;

struct Check {
    rp::cli::ToolSpec spec;
    FieldRef free, image, needed, forName, time, hKind, hMessage, hRemedy, hDetails;
};

auto makeCheck() -> Check;

}  // namespace boardcheck

#endif
