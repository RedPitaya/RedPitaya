#include <gtest/gtest.h>

#include <cstdio>
#include <memory>
#include <string>

#include "rp-cli/output.h"

using rp::cli::Error;
using rp::cli::Exit;
using rp::cli::Json;
using rp::cli::Output;
using rp::cli::OutputMode;
using rp::cli::Verbosity;

namespace {

struct Streams {
    std::FILE* out = std::tmpfile();
    std::FILE* err = std::tmpfile();
    ~Streams() {
        std::fclose(out);
        std::fclose(err);
    }
    static auto read(std::FILE* f) -> std::string {
        std::fflush(f);
        std::rewind(f);
        std::string s;
        char buf[1024];
        size_t n = 0;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
            s.append(buf, n);
        }
        return s;
    }
    auto outText() -> std::string { return read(out); }
    auto errText() -> std::string { return read(err); }
};

// Replaces the "elapsed_s" value so envelopes can be compared literally.
auto stripElapsed(std::string s) -> std::string {
    const auto pos = s.find("\"elapsed_s\":");
    if (pos == std::string::npos) {
        return s;
    }
    const auto end = s.find('}', pos);
    return s.substr(0, pos) + "\"elapsed_s\":X" + s.substr(end);
}

}  // namespace

TEST(Output, JsonSuccessEnvelope) {
    Streams st;
    Output out("profiles", OutputMode::Json, Verbosity::Normal, st.out, st.err);
    out.result()["fpga"] = "z10_125";
    EXPECT_EQ(out.finishOk(), 0);
    EXPECT_EQ(stripElapsed(st.outText()),
              R"({"schema":"rp-cli/1","tool":"profiles","ok":true,"result":{"fpga":"z10_125"},"warnings":[],"elapsed_s":X})"
              "\n");
    EXPECT_EQ(st.errText(), "");
}

TEST(Output, JsonErrorEnvelope) {
    Streams st;
    Output out("profiles", OutputMode::Json, Verbosity::Normal, st.out, st.err);
    Json details = Json::object();
    details["key"] = "foo";
    EXPECT_EQ(out.finishError(Error{Exit::Param, "Unknown key 'foo'", "", details}), 2);
    const std::string text = stripElapsed(st.outText());
    EXPECT_EQ(text,
              R"({"schema":"rp-cli/1","tool":"profiles","ok":false,"error":{"code":2,"name":"E_PARAM",)"
              R"("message":"Unknown key 'foo'","remedy":"Check the options: run the tool with --help or --describe.",)"
              R"("details":{"key":"foo"}},"warnings":[],"elapsed_s":X})"
              "\n");
}

TEST(Output, JsonModeWritesExactlyOneLineToStdout) {
    Streams st;
    Output out("t", OutputMode::Json, Verbosity::Verbose, st.out, st.err);
    out.info("info message");
    out.debug("debug message");
    out.warn("careful");
    out.result()["text"] = "line1\nline2";
    out.finishOk();
    const std::string text = st.outText();
    ASSERT_FALSE(text.empty());
    EXPECT_EQ(text.find('\n'), text.size() - 1);
    EXPECT_NE(st.errText().find("info message"), std::string::npos);
}

TEST(Output, WarningsGoToEnvelopeAndStderr) {
    Streams st;
    Output out("t", OutputMode::Json, Verbosity::Normal, st.out, st.err);
    Json details = Json::object();
    details["option"] = "-x";
    out.warn("Option -x is deprecated", details);
    out.finishOk();
    EXPECT_NE(st.outText().find(R"("warnings":[{"message":"Option -x is deprecated","details":{"option":"-x"}}])"), std::string::npos);
    EXPECT_EQ(st.errText(), "t: warning: Option -x is deprecated\n");
}

TEST(Output, TextModeErrorGoesToStderr) {
    Streams st;
    Output out("profiles", OutputMode::Text, Verbosity::Normal, st.out, st.err);
    EXPECT_EQ(out.finishError(Error{Exit::Hw, "EEPROM read failed", "Run 'profiles -c'", Json::object()}), 6);
    EXPECT_EQ(st.outText(), "");
    EXPECT_EQ(st.errText(), "profiles: error: EEPROM read failed\nprofiles: hint: Run 'profiles -c'\n");
}

TEST(Output, TextModeWithoutRemedyPrintsNoHint) {
    Streams st;
    Output out("t", OutputMode::Text, Verbosity::Normal, st.out, st.err);
    out.finishError(Error{Exit::Param, "Bad option", "", Json::object()});
    EXPECT_EQ(st.errText(), "t: error: Bad option\n");
}

TEST(Output, TextModeSuccessPrintsNothing) {
    Streams st;
    Output out("t", OutputMode::Text, Verbosity::Normal, st.out, st.err);
    std::fputs("legacy output\n", out.text());
    EXPECT_EQ(out.finishOk(), 0);
    EXPECT_EQ(st.outText(), "legacy output\n");
}

TEST(Output, Verbosity) {
    {
        Streams st;
        Output out("t", OutputMode::Text, Verbosity::Quiet, st.out, st.err);
        out.info("i");
        out.debug("d");
        EXPECT_EQ(st.errText(), "");
    }
    {
        Streams st;
        Output out("t", OutputMode::Text, Verbosity::Normal, st.out, st.err);
        out.info("i");
        out.debug("d");
        EXPECT_EQ(st.errText(), "i\n");
    }
    {
        Streams st;
        Output out("t", OutputMode::Text, Verbosity::Verbose, st.out, st.err);
        out.info("i");
        out.debug("d");
        EXPECT_EQ(st.errText(), "i\nd\n");
    }
}

TEST(Output, FinishOnlyOnce) {
    Streams st;
    Output out("t", OutputMode::Json, Verbosity::Normal, st.out, st.err);
    out.finishOk();
    out.finishOk();
    EXPECT_EQ(out.finishError(Error{Exit::Hw, "late", "", Json::object()}), 6);
    const std::string text = st.outText();
    EXPECT_EQ(text.find('\n'), text.size() - 1);  // still one envelope on stdout
    EXPECT_TRUE(out.finished());
    EXPECT_EQ(st.errText(), "t: error after the result was printed: late\n");  // not lost
}

TEST(Output, WarningWithoutDetailsHasEmptyObject) {
    Streams st;
    Output out("t", OutputMode::Json, Verbosity::Normal, st.out, st.err);
    out.warn("plain");
    out.warn("explicit null", Json());
    out.finishOk();
    EXPECT_NE(st.outText().find(R"("warnings":[{"message":"plain","details":{}},{"message":"explicit null","details":{}}])"), std::string::npos);
}

TEST(Output, ErrorWithNullDetailsHasEmptyObject) {
    Streams st;
    Output out("t", OutputMode::Json, Verbosity::Normal, st.out, st.err);
    out.finishError(Error{Exit::Hw, "x", "", Json()});
    EXPECT_NE(st.outText().find(R"("details":{}})"), std::string::npos);
}

namespace {
// A stream whose writes fail like a full disk.
auto openFull() -> std::FILE* {
    return std::fopen("/dev/full", "w");
}
}  // namespace

TEST(Output, JsonEnvelopeWriteFailureIsIoError) {
    std::FILE* full = openFull();
    ASSERT_NE(full, nullptr);
    Streams st;
    Output out("t", OutputMode::Json, Verbosity::Normal, full, st.err);
    out.result()["v"] = 1;
    EXPECT_EQ(out.finishOk(), 10);
    EXPECT_NE(st.errText().find("t: error: cannot write the output to stdout: No space left on device"), std::string::npos) << st.errText();
    std::fclose(full);
}

TEST(Output, TextOutputWriteFailureIsIoError) {
    std::FILE* full = openFull();
    ASSERT_NE(full, nullptr);
    Streams st;
    Output out("t", OutputMode::Text, Verbosity::Normal, full, st.err);
    std::fputs("legacy value\n", out.text());  // buffered: fails at the flush in finishOk()
    EXPECT_EQ(out.finishOk(), 10);
    EXPECT_NE(st.errText().find("cannot write the output to stdout"), std::string::npos);
    std::fclose(full);
}

TEST(Output, ErrorEnvelopeWriteFailureKeepsErrorCode) {
    std::FILE* full = openFull();
    ASSERT_NE(full, nullptr);
    Streams st;
    Output out("t", OutputMode::Json, Verbosity::Normal, full, st.err);
    EXPECT_EQ(out.finishError(Error{Exit::Range, "Too big", "", Json::object()}), 3);
    const std::string err = st.errText();
    EXPECT_NE(err.find("cannot write the output to stdout"), std::string::npos);
    EXPECT_NE(err.find("t: error: Too big"), std::string::npos);  // the error itself is not lost
    std::fclose(full);
}
