/**
 * @brief The option table of rp-spectrum.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "spectrum_spec.h"

#include <optional>

namespace spectool {

using rp::cli::Exit;
using rp::cli::FieldType;
using rp::cli::Range;
using rp::cli::ToolSpec;
using rp::cli::Type;
namespace board = rp::cli::board;
namespace files = rp::cli::files;

auto windowNames() -> const std::vector<std::string>& {
    static const std::vector<std::string> names = {"rect", "hanning", "hamming", "blackman_harris", "flat_top", "kaiser_4", "kaiser_8"};
    return names;
}

auto makeSpectrum(const board::Context& ctx) -> Spectrum {
    Spectrum s{ToolSpec("rp-spectrum", "Measure the spectrum of the fast ADC inputs: the peak of every input, the spectrum as CSV or into a file."), {}, {}};
    ToolSpec& spec = s.spec;
    board::applyModel(spec, ctx);
    spec.description(
        "The measurement of the old spectrum (the same decimation, window, FFT and peaks of rp-dsp) with the checks of rp-cli: it "
        "never resets the board, waits for every capture at most its length plus --timeout (E_TIMEOUT) and ends with E_BUSY while "
        "a web application, the SCPI server, the streaming server, another lease or another tool holds the acquisition. The text "
        "has the lines of the old spectrum with the inputs numbered from 1 (ch1, ch2, ...). With --out the spectrum goes to the "
        "file and the peaks to the terminal: csv (one row per frequency), bin (float32 dBm, a channel per input; the frequency of "
        "point i is first_hz + i * resolution_hz of the result) or bin_freq (the same with channel id 0 first: the frequency of "
        "every point in Hz, a file that reads without the result).");

    const bool known = ctx.available();
    const std::optional<Range> freq = known && ctx.facts().spectrumMaxHz > 0 ? std::optional(Range{0, static_cast<double>(ctx.facts().spectrumMaxHz)}) : std::nullopt;

    const auto o = [&](const char* name, const char* group) -> rp::cli::OptionSpec& { return spec.option(name).group(group); };
    o("min", "Spectrum").shortName('m').type(Type::Float).unit("Hz").range(freq).def(0.0).help("The lowest frequency of the result and of the peak search");
    auto& max = o("max", "Spectrum").shortName('M').type(Type::Float).unit("Hz").range(freq).help(
        "The highest frequency: it sets the decimation (16 periods of it in a capture); by default the highest of the model");
    if (freq) {
        max.def(freq->max);
    }
    o("window", "Spectrum").shortName('W').type(Type::Enum).choices(windowNames()).def(std::string("hanning")).help("The window function before the FFT");
    o("count", "Spectrum").shortName('c').type(Type::UInt).range(Range{1, 1000}).def(uint64_t(1))
        .help("Measurements one after the other, each with its peak");
    o("average", "Spectrum").shortName('a').type(Type::Bool).def(true).help("Every measurement averages 10 captures (in dB); --no-average or -n: one capture");
    o("no_average", "Spectrum").shortName('n').conflictsWith("average").help("One capture per measurement (as --no-average)");
    o("values", "Text").shortName('v').help("Text: the peak of every input in every unit of rp-dsp (dBm, V, dBu, dBV, dBuV, mW, dBW) instead of dB");
    o("csv", "Text").shortName('C').conflictsWith("csv_limit").help("Text: the averaged spectrum as CSV, Frequency (Hz) and a column (dB) per input; one measurement");
    o("csv_limit", "Text").shortName('L').alias("--csv-limit").help(
        "Text: the lowest and the highest level of every frequency over all captures as CSV; with --out CSV the file gets these columns too");
    spec.addTimeoutOption("5s");

    s.out = files::addOutputOptions(spec, {files::Format::Csv, files::Format::Bin, files::Format::BinFreq});

    Fields& f = s.f;
    const auto m = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("spectrum.") + name, type, help); };
    f.window = m("window", FieldType::String, "The window function");
    f.minHz = m("min_hz", FieldType::Float, "The lowest frequency asked for").unit("Hz");
    f.maxHz = m("max_hz", FieldType::Float, "The highest frequency asked for").unit("Hz");
    f.decimation = m("decimation", FieldType::UInt, "Decimation of the captures (from --max)");
    f.rateHz = m("rate_hz", FieldType::Float, "Sample rate: ADC rate / decimation").unit("Hz");
    f.resolutionHz = m("resolution_hz", FieldType::Float, "The distance of two frequencies of the spectrum: rate / 16384").unit("Hz");
    f.firstHz = m("first_hz", FieldType::Float, "The first frequency of the spectrum in the range; the file has the points from it in steps of resolution_hz; "
                                                "null without points")
                    .unit("Hz")
                    .nullable();
    f.points = m("points", FieldType::UInt, "Frequencies of the spectrum between min_hz and max_hz (the rows of the file)");
    f.count = m("count", FieldType::UInt, "Measurements");
    f.averages = m("averages", FieldType::UInt, "Captures per measurement (10 with averaging, else 1)");
    const auto c = [&](const char* name, FieldType type, const char* help) { return spec.field(std::string("channels[].") + name, type, help); };
    f.channel = c("channel", FieldType::UInt, "Input (1, 2, ...; ch1, ch2, ... in the text)");
    f.peakFrequencyHz = c("peak_frequency_hz", FieldType::Float, "Frequency of the highest peak of all captures (the line 'peak summary')").unit("Hz");
    f.peakDbm = c("peak_dbm", FieldType::Float, "Level of that peak").unit("dBm");
    f.peakV = c("peak_v", FieldType::Float, "Amplitude of the peak of the last capture").unit("V");
    f.noiseFloorDbm = c("noise_floor_dbm", FieldType::Float, "The median level of the averaged spectrum in the range; null without points").unit("dBm").nullable();
    f.mIndex = spec.field("measurements[].index", FieldType::UInt, "0, 1, ...");
    f.mChannel = spec.field("measurements[].channels[].channel", FieldType::UInt, "Input");
    f.mPeakFrequencyHz = spec.field("measurements[].channels[].peak_frequency_hz", FieldType::Float, "Frequency of the peak of its last capture").unit("Hz");
    f.mPeakDbm = spec.field("measurements[].channels[].peak_dbm", FieldType::Float, "Level of that peak").unit("dBm");

    spec.exitCodes({Exit::Busy, Exit::Timeout, Exit::Hw, Exit::Interrupted});
    // runnableOnMock: no signal needed, no file; the unit tests run them on FakeHw (runExamples)
    spec.example({"--json", "The peak of every input over the whole band (10 captures averaged)", true});
    spec.example({"-m 1k -M 100k -W flat_top --json", "The peaks between 1 kHz and 100 kHz, flat top window (exact levels)", true});
    spec.example({"-M 1M --count 5 --no-average --json", "Five single captures up to 1 MHz, the peak of each", true});
    spec.example({"-m 1 -M 20M -W flat_top --out /root/spectrum.csv --json", "The spectrum up to 20 MHz as CSV: freq_hz, ch1_dbm, ...", false});
    spec.example({"-M 100k -L -c 10 --out /root/limits.csv --json", "The lowest and highest level of every frequency over 10 measurements", false});
    spec.example({"-M 100k --out tcp://192.168.1.10:9000 --format bin --json", "The spectrum (float32 dBm per input) sent to a host", false});
    spec.example({"-M 1M --out /root/spectrum.bin --format bin_freq --json", "BIN with the frequencies as channel 0: the file alone gives the spectrum", false});
    spec.addStandardOptions();
    return s;
}

}  // namespace spectool
