/**
 * @brief Version of the ecosystem build the library was compiled in.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_CLI_VERSION_H
#define RP_CLI_VERSION_H

namespace rp::cli {

// VERSION and REVISION of the build ("3.05-918", "7b72686cc"); "0.00-0000" and "devbuild" in a
// developer build. The tools are built in the same ecosystem build, so this is their version too.
auto buildVersion() -> const char*;
auto buildRevision() -> const char*;

}  // namespace rp::cli

#endif  // RP_CLI_VERSION_H
