/**
 * @brief The option table of rp-board-check.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "check_spec.h"

namespace boardcheck {

using rp::cli::FieldType;
using rp::cli::ToolSpec;
using rp::cli::Type;

auto makeCheck() -> Check {
    Check c{ToolSpec("rp-board-check", "Is the board free for a program that loads an FPGA image? Exit 0 free, E_BUSY held, naming every holder."), {}, {}, {}, {}, {}, {}, {}, {}, {}};
    ToolSpec& spec = c.spec;
    spec.usageLine("rp-board-check --image NAME [--for NAME] [--report FILE] [--token-file FILE]");
    spec.description(
        "For the services that load their own FPGA image (redpitaya_streaming, redpitaya_scpi: ExecCondition= of their units) "
        "and for scripts. Holders: the lease of another owner, a web application, the SCPI server, the streaming server, a "
        "console tool working on the board (its subsystem lock). The loaded image itself is no holder: the caller replaces it. "
        "Reads files only (/tmp, /proc, /run/redpitaya), changes nothing but --report and --token-file. The lease owner "
        "passes his token in RP_LEASE_TOKEN or, for a service started by nginx, in --token-file (read and removed).");
    spec.option("image").type(Type::String).help("The FPGA image the caller loads: stream_app, v0.94, logic, ...");
    spec.option("for").type(Type::String).def(std::string("a program")).help("Who asks, for the messages: \"the streaming server\"");
    spec.option("report").type(Type::Path).help("Also write the result (the JSON result of --json) to this file, atomically (its directory must exist)");
    spec.option("token_file").alias("--token-file").type(Type::Path).help("A file with the lease token of the caller; read and removed");

    const auto f = [&](const char* name, FieldType type, const char* help) { return spec.field(name, type, help); };
    c.free = f("free", FieldType::Bool, "Nobody holds the board");
    c.image = f("image", FieldType::String, "The loaded FPGA image (loaded_fpga.inf); null if none").nullable();
    c.needed = f("needed", FieldType::String, "--image");
    c.forName = f("for", FieldType::String, "--for");
    c.time = f("time", FieldType::String, "When it was checked (UTC, ISO 8601)");
    c.hKind = f("holders[].kind", FieldType::String, "lease, web_app, service or tool");
    c.hMessage = f("holders[].message", FieldType::String, "Who holds the board");
    c.hRemedy = f("holders[].remedy", FieldType::String, "How to free it");
    c.hDetails = f("holders[].details", FieldType::Any, "For programs: the application, the unit, the tool and its pid, the lease owner");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Io});
    // runnableOnMock: reads files only; the unit test runs it on an empty tree (runExamples)
    spec.example({"--image stream_app --for streaming-server --json", "Can the streaming server take the FPGA now?", true});
    spec.example({"--image v0.94 --for scpi-server --report /run/redpitaya/scpi/start_check.json", "The check of redpitaya_scpi.service before it loads v0.94", false});
    spec.addStandardOptions();
    return c;
}

}  // namespace boardcheck
