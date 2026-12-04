/**
 * @brief The option table and the result fields of rp-la.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "la_spec.h"

#include "decoders.h"
#include "rle.h"

namespace latool {

using rp::cli::FieldType;
using rp::cli::Kind;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;
namespace files = rp::cli::files;

namespace {

auto declareDecoders(ToolSpec& spec, const char* action, DecoderFields& f) -> void {
    const auto d = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("decoders[].") + name, type, help).action(action); };
    f.name = d("name", FieldType::String, "uart, spi, i2c or can");
    f.settings = d("settings", FieldType::String, "--decode as given");
    f.packets = d("packets", FieldType::UInt, "Items it decoded (bytes, words, bits of the frame)");
    f.errors = d("errors", FieldType::UInt, "Items that are errors of the protocol (parity, start, stop bit; CAN form and stuffing)");
    f.pTimeS = d("first[].time_s", FieldType::Float, "Its start from the trigger (from the first sample of a file without --pre)").unit("s");
    f.pDurationS = d("first[].duration_s", FieldType::Float, "Its length").unit("s");
    f.pLine = d("first[].line", FieldType::String, "The signal: rx, tx, mosi, miso, sda, ...");
    f.pAnnotation = d("first[].annotation", FieldType::String, "What it is (librp-la): Data, Start bit, Parity error, ...");
    f.pValue = d("first[].value", FieldType::UInt, "Its value");
    f.pBits = d("first[].bits", FieldType::Float, "Bits it holds").unit("bit");
    f.pError = d("first[].error", FieldType::Bool, "An error of the protocol");
}

}  // namespace

auto makeLa(const board::Context& ctx) -> La {
    La a{ToolSpec("rp-la", "Capture the 8 lines of the logic analyzer (DIO0_P..DIO7_P): a trigger, a summary of every line, a file, protocol decoders."),
};
    ToolSpec& spec = a.spec;
    board::applyModel(spec, ctx);
    spec.usageLine("rp-la [--capture|--decode-file|--status|--restore-fpga] [OPTIONS]");
    std::string decoders;
    for (const auto& h : decoderHelp()) {
        decoders += "\n  " + h;
    }
    spec.description(
        "Needs the FPGA image 'logic': without it E_BUSY, --load-fpga loads it (when nothing else holds the board) and leaves it, "
        "--restore-fpga loads v0.94 again. Lines DIN0..DIN7 are DIO0_P..DIO7_P (inputs only while 'logic' is loaded). Waits for the "
        "trigger at most --timeout (E_TIMEOUT); without --trigger the capture starts at once. Levels on several lines and an edge on "
        "one line are ANDed. The summary gives every line its levels, edges, frequency and duty; --out writes the capture as rle "
        "(the words of the FPGA, as la_pro keeps them), vcd (PulseView, GTKWave) or csv (one row per change). --decode runs a "
        "protocol decoder on the capture (repeatable); --decode-file runs them on an rle file without the board. Decoders and their "
        "keys (default values):" +
        decoders);

    spec.action("capture").alias("--capture").isDefault().kind(Kind::Configure).help("One capture (the default action)");
    spec.action("decode_file").alias("--decode-file").help("Run the --decode decoders on an rle file (--in) at --rate; no board needed");
    spec.action("status").alias("--status").noOptions().help("The FPGA image and who holds the logic analyzer; takes nothing");
    spec.action("restore_fpga").alias("--restore-fpga").kind(Kind::Configure).noOptions().help("Load the FPGA image v0.94 again (the image of the other tools)");

    std::vector<std::string> lines;
    for (int i = 0; i < kLines; ++i) {
        lines.push_back(lineName(i));
    }
    const auto o = [&](const char* name, const char* group) -> rp::cli::OptionSpec& { return spec.option(name).group(group); };
    o("rate", "Capture").type(Type::Float).unit("Hz").range(Range{1, 250e6})
        .help("Sample rate: the FPGA clock (125 MHz; 122.88 MHz SDRlab, 250 MHz 250-12) / a whole decimation 1..1024, the nearest one");
    o("decimation", "Capture").type(Type::UInt).range(Range{1, double(kMaxDecimation)}).conflictsWith("rate").def(uint64_t(1))
        .help("Decimation: the sample rate is the FPGA clock / decimation");
    o("pre", "Capture").type(Type::Size).unit("samples").range(Range{0, double(kMaxSide)}).def(uint64_t(0)).help("Samples before the trigger (the FPGA keeps one more: the trigger sample is the (pre + 1)th)");
    o("pre_time", "Capture").alias("--pre-time").type(Type::Duration).conflictsWith("pre").help("The same as a time (rounded to samples)");
    o("post", "Capture").type(Type::Size).unit("samples").range(Range{1, double(kMaxSide)}).def(uint64_t(1000000))
        .help("Samples from the trigger on, the trigger sample with them (pre + post samples in all)");
    o("post_time", "Capture").alias("--post-time").type(Type::Duration).conflictsWith("post").help("The same as a time (rounded to samples)");
    o("trigger", "Trigger").type(Type::KeyValue).choices(lines).repeatable()
        .help("LINE=rising|falling|both|high|low: an edge on one line, levels on any; all must hold (none: start at once)");
    o("mode", "Capture").type(Type::Enum).choices({"basic", "pro"}).def(std::string("basic")).help("pro: every input inverted in the FPGA (la_pro with an external unit)");
    o("load_fpga", "FPGA").alias("--load-fpga").help("Load the image 'logic' if another one is loaded and nothing holds the board; it stays loaded");
    o("decode", "Decoders").type(Type::String).repeatable().help("TYPE:KEY=VALUE,... e.g. uart:rx=DIN0,baud=115200 (see the description)");
    o("decoded_out", "Decoders").alias("--decoded-out").type(Type::Path).help("Every decoded item into this CSV file (the result has the first " +
                                                                              std::to_string(kFirstPackets) + ")");
    o("in", "Decoders").type(Type::Path).help("The rle file of --decode-file (rp-la --out x.rle, or la_pro's /tmp/logic/rle_logic_data.bin)");
    spec.addTimeoutOption("10s");
    a.out = files::addOutputOptions(spec, {files::Format::Rle, files::Format::Vcd, files::Format::Csv}, "capture");
    a.decodeOut = files::addOutputFields(spec, a.out, "decode_file");

    // capture
    const auto c = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("capture.") + name, type, help).action("capture"); };
    a.rateHz = c("rate_hz", FieldType::Float, "Sample rate").unit("Hz");
    a.decimation = c("decimation", FieldType::UInt, "Decimation");
    a.preSamples = c("pre_samples", FieldType::UInt, "Samples before the trigger, as asked").unit("samples");
    a.postSamples = c("post_samples", FieldType::UInt, "Samples from the trigger on").unit("samples");
    a.samples = c("samples", FieldType::UInt, "Samples in the capture (fewer than pre + post if the DMA ring overflowed)").unit("samples");
    a.words = c("words", FieldType::UInt, "RLE words of the capture (2 bytes each)");
    a.triggerSample = c("trigger_index", FieldType::UInt, "The trigger sample (the first sample is 0): of an edge its first sample at the new level; pre + 1 in a whole capture");
    a.trigger = c("trigger", FieldType::String, "The trigger as given (DIN0=rising,DIN2=high), or now");
    a.triggeredBy = c("triggered_by", FieldType::String, "trigger (the condition held) or software (now)");
    a.mode = c("mode", FieldType::String, "basic or pro");
    a.waitedS = c("waited_s", FieldType::Float, "From the start to the end of the capture").unit("s");
    a.durationS = c("duration_s", FieldType::Float, "Samples / rate").unit("s");
    a.image = c("fpga_image", FieldType::String, "The FPGA image it ran on");
    a.loadedImage = c("replaced_image", FieldType::String, "The image --load-fpga replaced; null if it loaded nothing").nullable();
    const auto l = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("lines[].") + name, type, help).action("capture"); };
    a.lines.line = l("line", FieldType::String, "DIN0..DIN7");
    a.lines.pin = l("pin", FieldType::String, "DIO0_P..DIO7_P");
    a.lines.first = l("first", FieldType::UInt, "Level at the first sample");
    a.lines.last = l("last", FieldType::UInt, "Level at the last sample");
    a.lines.rising = l("rising_edges", FieldType::UInt, "Rising edges");
    a.lines.falling = l("falling_edges", FieldType::UInt, "Falling edges");
    a.lines.firstEdgeS = l("first_edge_s", FieldType::Float, "Its first edge from the trigger; null without edges").unit("s").nullable();
    a.lines.lastEdgeS = l("last_edge_s", FieldType::Float, "Its last edge from the trigger; null without edges").unit("s").nullable();
    a.lines.frequencyHz = l("frequency_hz", FieldType::Float, "From its rising edges (2 or more); null otherwise").unit("Hz").nullable();
    a.lines.dutyPct = l("high_pct", FieldType::Float, "Part of the capture it is high").unit("%");
    declareDecoders(spec, "capture", a.decoders);

    // decode_file
    const auto df = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("file.") + name, type, help).action("decode_file"); };
    a.fileRateHz = df("rate_hz", FieldType::Float, "The sample rate it was decoded at").unit("Hz");
    a.fileSamples = df("samples", FieldType::UInt, "Samples in the file").unit("samples");
    a.fileWords = df("words", FieldType::UInt, "RLE words in the file");
    declareDecoders(spec, "decode_file", a.fileDecoders);

    // status
    const auto st = [&](const char* name, FieldType type, const char* help) { return spec.field(name, type, help).action("status"); };
    a.stImage = st("image", FieldType::String, "The FPGA image (loaded_fpga.inf); null if none").nullable();
    a.stLogicImage = st("logic_image", FieldType::Bool, "The image 'logic' is loaded");
    a.stReady = st("ready", FieldType::Bool, "A capture can start now: 'logic' loaded and nobody holds it");
    a.stBusyBy = st("busy_by", FieldType::String, "Who holds it, or what to load; null if ready").nullable();

    // restore_fpga
    a.rsImage = spec.field("image", FieldType::String, "The FPGA image now").action("restore_fpga");
    a.rsPrevious = spec.field("replaced_image", FieldType::String, "The image it replaced; null if v0.94 was loaded already").action("restore_fpga").nullable();

    spec.exitCodes({rp::cli::Exit::Busy, rp::cli::Exit::Timeout, rp::cli::Exit::Hw, rp::cli::Exit::Io, rp::cli::Exit::Interrupted});
    spec.example({"--load-fpga --post 100k --json", "Load 'logic' if needed, 100000 samples now: levels, edges, frequency of every line", false});
    spec.example({"--trigger DIN0=rising --pre 1000 --post 1M --rate 25M --timeout 5s --json", "Wait up to 5 s for a rising edge on DIN0, 1000 samples before it", false});
    spec.example({"--trigger DIN1=falling --trigger DIN2=low --out /root/cap.vcd --json", "A falling edge on DIN1 while DIN2 is low; the capture as VCD", false});
    spec.example({"--trigger DIN0=falling --post 200k --rate 5M --decode uart:rx=DIN0,baud=115200 --json", "Decode UART on DIN0", false});
    spec.example({"--decode-file --in /root/cap.rle --rate 125M --decode spi:clk=DIN0,mosi=DIN1,cs=DIN3 --json", "Decode SPI in a capture file", false});
    spec.example({"--restore-fpga --json", "Load v0.94 again for the other tools", false});
    spec.addStandardOptions();
    return a;
}

}  // namespace latool
