/**
 * @brief rp-board-check: is the board free for a program that loads an FPGA image (rp-cli).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "check_body.h"
#include "check_spec.h"
#include "rp-cli/run.h"

int main(int argc, char** argv) {
    const boardcheck::Check check = boardcheck::makeCheck();
    return rp::cli::run(check.spec, argc, argv, [&](const rp::cli::Values& values, rp::cli::Output& out) { return boardcheck::run(check, values, out); });
}
