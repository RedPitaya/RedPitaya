/**
 * @brief Version of the ecosystem build the library was compiled in.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/version.h"

#define RP_CLI_STR(s) #s
#define RP_CLI_XSTR(s) RP_CLI_STR(s)

namespace rp::cli {

auto buildVersion() -> const char* {
#ifdef RP_CLI_VERSION
    return RP_CLI_XSTR(RP_CLI_VERSION);
#else
    return "0.00-0000";
#endif
}

auto buildRevision() -> const char* {
#ifdef RP_CLI_REVISION
    return RP_CLI_XSTR(RP_CLI_REVISION);
#else
    return "devbuild";
#endif
}

}  // namespace rp::cli
