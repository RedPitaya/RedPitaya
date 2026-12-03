/**
 * @brief The summary of a capture for the JSON result: levels, frequency, duty, edges, clipping
 *        and a preview of at most a few hundred points. The samples stay where they are.
 *
 *   stats::Signal s = stats::Signal::counts(buffer, n, rateHz, voltsPerCount, offsetV, 16);
 *   const auto summary = stats::summarize(s);                 // two passes over the buffer
 *   const auto f = stats::declareFields(spec, "channels[]");  // in the table
 *   stats::write(out, f, channelIndex, summary);              // in the body
 *
 * The frequency is the one of the desktop client (rpsa_client_qt): the rising crossings of the
 * level (the middle of min..max unless given) with a hysteresis of 10 % of peak-to-peak; the moment
 * of a crossing is interpolated between the two samples around the level; the frequency is that of
 * the whole periods between the first and the last crossing. Fewer than two crossings: none.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */
#ifndef RP_CLI_STATS_H
#define RP_CLI_STATS_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "rp-cli/output.h"
#include "rp-cli/spec.h"

namespace rp::cli::stats {

enum class SampleType { Float32, Int16, Int8 };

// The samples of one channel: volts = sample * scale + offset.
struct Signal {
    const void* data = nullptr;
    size_t samples = 0;
    SampleType type = SampleType::Float32;
    double rateHz = 0;  // 0: unknown (no frequency, no times)
    double scale = 1;
    double offset = 0;
    // A sample at or beyond these (in sample units) is clipped: the input is overloaded
    std::optional<double> clipLow, clipHigh;

    static auto volts(const float* data, size_t n, double rateHz) -> Signal;
    // Counts of a converter of `bits` bits: clipped at its smallest and largest code.
    static auto counts(const int16_t* data, size_t n, double rateHz, double voltsPerCount, double offsetV, int bits) -> Signal;
};

struct Options {
    std::optional<double> levelV;    // the crossing level; default the middle of min..max
    double hysteresisFraction = 0.1;  // of peak-to-peak
    size_t previewBins = 200;         // 0: no preview
};

struct Summary {
    uint64_t samples = 0;
    double minV = 0, maxV = 0, meanV = 0;
    double rmsV = 0;    // with the DC part
    double acRmsV = 0;  // without it (standard deviation)
    double peakToPeakV = 0;
    uint64_t clippedSamples = 0;
    double levelV = 0, hysteresisV = 0;
    uint64_t risingEdges = 0, fallingEdges = 0;
    std::optional<double> frequencyHz;    // two rising crossings or more
    uint64_t periods = 0;                 // whole periods of the estimate
    std::optional<double> periodJitterS;  // standard deviation of the periods; three crossings or more
    std::optional<double> dutyPct;        // the share above the level over the whole periods
    std::vector<float> previewMinV, previewMaxV;
    std::optional<double> previewBinS;  // the length of a bin (rate known)
};

// Two passes over the samples: levels, clipping and the preview, then the crossings.
auto summarize(const Signal& signal, const Options& options = {}) -> Summary;

// ---- digital lines (dio, la_capture)

struct BitEdges {
    uint64_t rising = 0, falling = 0;
    bool first = false, last = false;  // the level of the first and the last sample
    std::vector<uint64_t> positions;   // sample index of the first edges (up to maxPositions)
};

auto edgesOfBit(const uint8_t* words, size_t n, unsigned bit, size_t maxPositions = 100) -> BitEdges;
auto edgesOfBit(const uint16_t* words, size_t n, unsigned bit, size_t maxPositions = 100) -> BitEdges;
auto edgesOfBit(const uint32_t* words, size_t n, unsigned bit, size_t maxPositions = 100) -> BitEdges;

// ---- the result

struct Fields {
    std::string array;  // "channels" of "channels[]"
    FieldRef samples, minV, maxV, meanV, rmsV, acRmsV, peakToPeakV, clippedSamples, levelV, hysteresisV;
    FieldRef risingEdges, fallingEdges, frequencyHz, periods, periodJitterS, dutyPct;
    FieldRef previewMinV, previewMaxV, previewBinS;
};

// The fields of a summary under `prefix`: an array at the top of the result ("channels[]").
auto declareFields(ToolSpec& spec, const std::string& prefix, const std::string& action = {}) -> Fields;
// Writes the summary of element `index` of that array.
auto write(Output& out, const Fields& fields, size_t index, const Summary& summary) -> void;
// The same in a nested array ("series[].channels[]"): one index per "[]" of the prefix.
auto write(Output& out, const Fields& fields, const std::vector<size_t>& indices, const Summary& summary) -> void;

}  // namespace rp::cli::stats

#endif  // RP_CLI_STATS_H
