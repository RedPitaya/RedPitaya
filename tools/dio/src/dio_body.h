/**
 * @brief The actions of dio (librp).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef DIO_BODY_H
#define DIO_BODY_H

#include "dio_spec.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"

namespace diotool {

auto run(const Dio& d, const rp::cli::board::Context& ctx, const rp::cli::Values& values, rp::cli::Output& out) -> int;

}  // namespace diotool

#endif  // DIO_BODY_H
