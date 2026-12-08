/**
 * @brief The option table of the lease tool.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "lease_spec.h"

#include "rp-cli/lease.h"

namespace lease {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::ToolSpec;
using rp::cli::Type;

namespace {

auto declareState(ToolSpec& spec, const char* action, LeaseFields::State& s) -> void {
    s.owner = spec.field("owner", FieldType::String, "Who holds the lease").action(action).nullable();
    s.client = spec.field("client", FieldType::String, "The MCP client of the owner").action(action).nullable();
    s.purpose = spec.field("purpose", FieldType::String, "What the board is leased for").action(action).nullable();
    s.since = spec.field("since", FieldType::Int, "When the lease was taken (unix time)").action(action).nullable();
    s.until = spec.field("until", FieldType::Int, "When the lease ends (unix time)").action(action).nullable();
    s.active = spec.field("active", FieldType::Bool, "The lease has not ended").action(action).nullable();
    s.remainingS = spec.field("remaining_s", FieldType::Int, "Seconds left").unit("s").action(action).nullable();
}

}  // namespace

auto makeLease() -> LeaseTool {
    LeaseTool t{ToolSpec("lease", "Lease the board: one owner at a time, seen by every host."), {}};
    ToolSpec& spec = t.spec;
    LeaseFields& f = t.fields;
    spec.description(
        "A lease keeps other owners off the board: the tools that drive the FPGA end with E_BUSY under a lease that is "
        "not theirs; reading tools are not stopped. The owner gets a token from --take and passes it to every tool "
        "in the environment variable RP_LEASE_TOKEN. The lease is kept in /run/redpitaya (a reboot ends it) and "
        "ends by itself after --ttl seconds; an expired lease is taken over by the next --take.");

    spec.action("show").alias("-s").alias("--show").noOptions().isDefault().help("Show the lease (no token needed)");
    spec.action("take")
        .alias("--take")
        .option("owner")
        .option("client")
        .option("purpose")
        .option("ttl")
        .kind(Kind::Configure)
        .help("Take the lease (or take it again with your token); prints the token");
    spec.action("renew").alias("--renew").option("ttl").kind(Kind::Configure).help("Extend your lease to --ttl seconds from now");
    spec.action("release").alias("--release").noOptions().kind(Kind::Configure).help("End your lease");
    spec.action("break").alias("--break").option("reason").kind(Kind::Destructive).help("End anyone's lease (logged with --reason)");

    spec.option("owner").type(Type::String).valueName("NAME").help("Who takes the lease; default: the user and the host the ssh session comes from");
    spec.option("client").type(Type::String).valueName("NAME").help("The MCP client of the owner");
    spec.option("purpose").type(Type::String).valueName("TEXT").help("What the board is leased for");
    spec.option("ttl").type(Type::Duration).range({1, static_cast<double>(rp::cli::board::kLeaseMaxTtl)}).help("How long the lease lasts: 600, 10min, 2h (needed by --take and --renew)");
    spec.option("reason").type(Type::String).valueName("TEXT").help("Why the lease is broken (needed by --break)");

    f.showLeased = spec.field("leased", FieldType::Bool, "There is a lease on file (active or expired)").action("show");
    declareState(spec, "show", f.show);
    f.takeToken = spec.field("token", FieldType::String, "Pass it to every tool in RP_LEASE_TOKEN").action("take");
    f.takeTakenOver = spec.field("taken_over", FieldType::Any, "The expired lease of another owner this one replaced").action("take").nullable();
    declareState(spec, "take", f.take);
    f.renewUntil = spec.field("until", FieldType::Int, "When the lease ends (unix time)").action("renew");
    f.renewRemainingS = spec.field("remaining_s", FieldType::Int, "Seconds left").unit("s").action("renew");
    f.releaseReleased = spec.field("released", FieldType::Bool, "A lease was ended (false: there was none)").action("release");
    f.breakBroken = spec.field("broken", FieldType::Any, "The lease that was ended, or null").action("break").nullable();
    f.breakReason = spec.field("reason", FieldType::String, "The reason given").action("break");

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Hw});
    // runnableOnMock: no token needed, so the unit test runs them in this order on a temporary
    // directory (runExamples); --renew and --release need the token of --take in RP_LEASE_TOKEN
    spec.example({"--json", "Who holds the board, until when, for what", true});
    spec.example({"--take --owner agent@host --client claude --purpose loop_test --ttl 10min --json", "Take the lease for 10 minutes; keep the token", true});
    spec.example({"--renew --ttl 600", "Another 10 minutes from now (RP_LEASE_TOKEN set; a bare number is seconds)", false});
    spec.example({"--release", "End the lease (RP_LEASE_TOKEN set)", false});
    spec.example({"--break --reason agent_hung", "End someone else's lease", true});
    spec.addStandardOptions();
    return t;
}

}  // namespace lease
