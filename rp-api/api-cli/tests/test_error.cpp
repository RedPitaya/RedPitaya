#include <gtest/gtest.h>

#include <set>
#include <string>

#include "rp-cli/error.h"

using rp::cli::CliError;
using rp::cli::defaultRemedy;
using rp::cli::Exit;
using rp::cli::exitName;
using rp::cli::fail;
using rp::cli::Json;
using rp::cli::toInt;

namespace {
const Exit kAll[] =
    {Exit::Ok, Exit::Generic, Exit::Param, Exit::Range, Exit::Busy, Exit::Timeout, Exit::Hw, Exit::Unsupported, Exit::Incomplete, Exit::Internal, Exit::Io, Exit::Interrupted};
}

TEST(Error, CodesAreStable) {
    EXPECT_EQ(toInt(Exit::Ok), 0);
    EXPECT_EQ(toInt(Exit::Generic), 1);
    EXPECT_EQ(toInt(Exit::Param), 2);
    EXPECT_EQ(toInt(Exit::Range), 3);
    EXPECT_EQ(toInt(Exit::Busy), 4);
    EXPECT_EQ(toInt(Exit::Timeout), 5);
    EXPECT_EQ(toInt(Exit::Hw), 6);
    EXPECT_EQ(toInt(Exit::Unsupported), 7);
    EXPECT_EQ(toInt(Exit::Incomplete), 8);
    EXPECT_EQ(toInt(Exit::Internal), 9);
    EXPECT_EQ(toInt(Exit::Io), 10);
    EXPECT_EQ(toInt(Exit::Interrupted), 130);
}

TEST(Error, NamesAreUniqueAndPrefixed) {
    std::set<std::string> names;
    for (const auto code : kAll) {
        const std::string name = exitName(code);
        EXPECT_TRUE(names.insert(name).second) << name;
        if (code != Exit::Ok) {
            EXPECT_EQ(name.rfind("E_", 0), 0u) << name;
        }
    }
    EXPECT_STREQ(exitName(Exit::Ok), "OK");
    EXPECT_STREQ(exitName(Exit::Param), "E_PARAM");
}

TEST(Error, EveryErrorHasRemedy) {
    for (const auto code : kAll) {
        if (code != Exit::Ok) {
            EXPECT_GT(std::string(defaultRemedy(code)).size(), 0u) << exitName(code);
        }
    }
}

TEST(Error, FailThrowsCliError) {
    Json details = Json::object();
    details["option"] = "size";
    try {
        fail(Exit::Range, "Size out of range", details, "Use 1..16384");
        FAIL() << "fail() returned";
    } catch (const CliError& e) {
        EXPECT_EQ(e.error().code, Exit::Range);
        EXPECT_EQ(e.error().message, "Size out of range");
        EXPECT_EQ(e.error().remedy, "Use 1..16384");
        EXPECT_EQ(e.error().details.at("option").asString(), "size");
        EXPECT_STREQ(e.what(), "Size out of range");
    }
}

TEST(Error, IoName) {
    EXPECT_STREQ(exitName(Exit::Io), "E_IO");
}
