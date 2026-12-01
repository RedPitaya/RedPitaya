#include <gtest/gtest.h>

#include <string>

#include "rp-cli/rp_codes.h"
#include "rp.h"
#include "rp_hw-profiles.h"

using rp::cli::Exit;
using rp::cli::fromHp;
using rp::cli::fromRp;

// Every RP_E* of rp.h has its name in the table; a new code of librp fails here until it is added.
TEST(RpCodes, TheTableFollowsRpH) {
#define CHECK_CODE(c) EXPECT_STREQ(rp::cli::rpCodeName(c), #c)
    CHECK_CODE(RP_EOED);
    CHECK_CODE(RP_EOMD);
    CHECK_CODE(RP_ECMD);
    CHECK_CODE(RP_EMMD);
    CHECK_CODE(RP_EUMD);
    CHECK_CODE(RP_EOOR);
    CHECK_CODE(RP_ELID);
    CHECK_CODE(RP_EMRO);
    CHECK_CODE(RP_EWIP);
    CHECK_CODE(RP_EPN);
    CHECK_CODE(RP_UIA);
    CHECK_CODE(RP_FCA);
    CHECK_CODE(RP_RCA);
    CHECK_CODE(RP_BTS);
    CHECK_CODE(RP_EIPV);
    CHECK_CODE(RP_EUF);
    CHECK_CODE(RP_ENN);
    CHECK_CODE(RP_EFOB);
    CHECK_CODE(RP_EFCB);
    CHECK_CODE(RP_EABA);
    CHECK_CODE(RP_EFRB);
    CHECK_CODE(RP_EFWB);
    CHECK_CODE(RP_EMNC);
    CHECK_CODE(RP_NOTS);
    CHECK_CODE(RP_EAM);
    CHECK_CODE(RP_EANI);
    CHECK_CODE(RP_EOP);
    CHECK_CODE(RP_ETIM);
    CHECK_CODE(RP_EIS);
    CHECK_CODE(RP_EID);
#undef CHECK_CODE
    EXPECT_STREQ(rp::cli::rpCodeName(RP_OK), "");
    EXPECT_STREQ(rp::cli::rpCodeName(25), "");  // not used by librp
    EXPECT_STREQ(rp::cli::rpCodeName(RP_EID + 1), "") << "a new code in rp.h: add it to rp_codes.cpp and here";
}

TEST(RpCodes, TheTableFollowsHwProfiles) {
#define CHECK_CODE(c) EXPECT_STREQ(rp::cli::hpCodeName(c), #c)
    CHECK_CODE(RP_HP_EAL);
    CHECK_CODE(RP_HP_EU);
    CHECK_CODE(RP_HP_ERE);
    CHECK_CODE(RP_HP_ERM);
    CHECK_CODE(RP_HP_EMU);
    CHECK_CODE(RP_HP_ECI);
#undef CHECK_CODE
    EXPECT_STREQ(rp::cli::hpCodeName(RP_HP_ECI + 1), "");
}

TEST(RpCodes, ExitCodes) {
    EXPECT_EQ(fromRp(RP_EOOR, "x").code, Exit::Range);
    EXPECT_EQ(fromRp(RP_EIPV, "x").code, Exit::Range);
    EXPECT_EQ(fromRp(RP_EPN, "x").code, Exit::Param);
    EXPECT_EQ(fromRp(RP_UIA, "x").code, Exit::Param);
    EXPECT_EQ(fromRp(RP_NOTS, "x").code, Exit::Unsupported);
    EXPECT_EQ(fromRp(RP_EUF, "x").code, Exit::Unsupported);
    EXPECT_EQ(fromRp(RP_ETIM, "x").code, Exit::Timeout);
    EXPECT_EQ(fromRp(RP_EAM, "x").code, Exit::Internal);
    EXPECT_EQ(fromRp(RP_EANI, "x").code, Exit::Internal);
    EXPECT_EQ(fromRp(RP_EOMD, "x").code, Exit::Hw);
    EXPECT_EQ(fromRp(RP_FCA, "x").code, Exit::Hw);
    EXPECT_EQ(fromRp(999, "x").code, Exit::Hw);
    EXPECT_EQ(fromHp(RP_HP_ECI, "x").code, Exit::Param);
    EXPECT_EQ(fromHp(RP_HP_EAL, "x").code, Exit::Internal);
    EXPECT_EQ(fromHp(RP_HP_EMU, "x").code, Exit::Hw);
}

TEST(RpCodes, MessageDetailsRemedy) {
    const auto e = fromRp(RP_EOMD, "rp_Init()");
    EXPECT_EQ(e.message, "rp_Init() failed: Failed to open memory device (librp code 2)");
    EXPECT_EQ(e.details.at("call").asString(), "rp_Init()");
    EXPECT_EQ(e.details.at("rp_code").asInt(), 2);
    EXPECT_EQ(e.details.at("rp_name").asString(), "RP_EOMD");
    EXPECT_NE(e.remedy.find("root"), std::string::npos);
    EXPECT_TRUE(fromRp(RP_EOOR, "x").remedy.empty());  // the default one of E_RANGE
    const auto u = fromRp(999, "f");
    EXPECT_TRUE(u.details.at("rp_name").isNull());
    EXPECT_EQ(u.message, "f failed: Unknown error (librp code 999)");
    const auto h = fromHp(RP_HP_ERE, "rp_HPGetModel");
    EXPECT_EQ(h.details.at("hp_name").asString(), "RP_HP_ERE");
    EXPECT_EQ(h.details.at("hp_code").asInt(), RP_HP_ERE);
}

namespace {

auto setOk() -> int {
    return RP_OK;
}
auto setOutOfRange() -> int {
    return RP_EOOR;
}

}  // namespace

TEST(RpCodes, TryMacros) {
    EXPECT_NO_THROW(RP_CLI_TRY(setOk()));
    try {
        RP_CLI_TRY(setOutOfRange());
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Range);
        EXPECT_EQ(e.error().details.at("call").asString(), "setOutOfRange()");
    }
    try {
        RP_CLI_TRY_HP(RP_HP_EMU);
        FAIL();
    } catch (const rp::cli::CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Hw);
        EXPECT_EQ(e.error().details.at("call").asString(), "RP_HP_EMU");
    }
    // the macro is one statement: safe in an unbraced if/else
    bool reached = false;
    if (reached)
        RP_CLI_TRY(setOutOfRange());
    else
        reached = true;
    EXPECT_TRUE(reached);
}
