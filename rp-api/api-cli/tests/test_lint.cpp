#include <gtest/gtest.h>

#include <string>

#include "rp-cli/lint.h"

using rp::cli::FieldType;
using rp::cli::lintNames;
using rp::cli::ToolSpec;
using rp::cli::Type;

namespace {

auto has(const std::vector<std::string>& problems, const std::string& part) -> bool {
    for (const auto& p : problems) {
        if (p.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST(Lint, AGoodTable) {
    ToolSpec spec("tool", "A tool");
    spec.option("freq").type(Type::Float).unit("Hz").help("Frequency");  // options: no unit suffix needed
    spec.action("print_all").alias("--print-all").help("All").arg("model_id", Type::UInt, "Model");
    spec.field("fast_adc.rate_hz", FieldType::UInt, "Rate").unit("Hz");
    spec.field("slow_adc[].full_scale_v", FieldType::Float, "Full scale").unit("V");
    spec.field("fast_adc.bits", FieldType::UInt, "Bits").unit("bit");
    spec.field("v", FieldType::Float, "Just the suffix").unit("V");
    spec.field("channels[].levels_v[]", FieldType::Float, "Arrays").unit("V");
    spec.field("name", FieldType::String, "No unit");
    spec.addStandardOptions();
    const auto problems = lintNames(spec);
    EXPECT_TRUE(problems.empty()) << problems.front();
}

TEST(Lint, BrokenRules) {
    ToolSpec spec("tool", "A tool");
    spec.option("end-freq").type(Type::Float).help("x");
    spec.option("Freq").type(Type::Float).help("x");
    spec.action("print-all").help("x").arg("Key", Type::String, "x");
    spec.field("user.value", FieldType::UInt, "x").unit("Hz");
    spec.field("level_mv", FieldType::Float, "x").unit("V");  // a different unit's suffix
    spec.field("adc_v", FieldType::Float, "x").unit("V");     // fine
    spec.field("hv", FieldType::Float, "x").unit("V");        // "hv" ends with "v" but not "_v"
    spec.field("temp_k", FieldType::Float, "x").unit("K");
    const auto p = lintNames(spec);
    EXPECT_TRUE(has(p, "option 'end-freq'"));
    EXPECT_TRUE(has(p, "option 'Freq'"));
    EXPECT_TRUE(has(p, "action 'print-all'"));
    EXPECT_TRUE(has(p, "argument 'Key'"));
    EXPECT_TRUE(has(p, "field 'user.value': the unit is Hz, the name must end with '_hz'"));
    EXPECT_TRUE(has(p, "field 'level_mv'"));
    EXPECT_FALSE(has(p, "field 'adc_v'"));
    EXPECT_TRUE(has(p, "field 'hv'"));
    EXPECT_TRUE(has(p, "no name suffix for the unit 'K'"));
    EXPECT_EQ(p.size(), 8u);
}

TEST(Lint, UnitSuffixes) {
    EXPECT_STREQ(rp::cli::unitSuffix("Hz"), "hz");
    EXPECT_STREQ(rp::cli::unitSuffix("bit"), "bits");
    EXPECT_STREQ(rp::cli::unitSuffix("samples"), "samples");
    EXPECT_EQ(rp::cli::unitSuffix("hz"), nullptr);  // units are case-sensitive: "Hz"
}

TEST(Lint, Examples) {
    ToolSpec spec("tool", "A tool");
    spec.option("freq").type(Type::Float).range({0, 100}).help("Frequency");
    spec.example({"--freq 50", "Fine"});
    spec.example({"", "No arguments"});
    spec.example({"--freq 500", "Out of range"});
    spec.example({"--fre 5", "A typo"});
    spec.addStandardOptions();
    spec.example({"--freq 1 --json", "A standard option"});
    const auto p = rp::cli::checkExamples(spec);
    ASSERT_EQ(p.size(), 2u) << (p.empty() ? "" : p.front());
    EXPECT_NE(p[0].find("example '--freq 500': Value 500 of --freq is out of range"), std::string::npos) << p[0];
    EXPECT_NE(p[1].find("example '--fre 5'"), std::string::npos) << p[1];
}
