/**
 * @brief The capture of the logic analyzer as the FPGA writes it, without librp-la: RLE words of two
 *        bytes (count - 1, then the 8 lines), the summary of every line, the changes, VCD and CSV.
 *
 * Nothing is unpacked into samples: a capture of 2^26 samples stays the size of its words.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_LA_RLE_H
#define RP_LA_RLE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace latool {

constexpr int kLines = 8;

// DIN0..DIN7 (the names of la_pro and the decoders) are DIO0_P..DIO7_P.
auto lineName(int line) -> std::string;  // "DIN0"
auto pinName(int line) -> std::string;   // "DIO0_P"
// "DIN3", "din3", "DIO3_P", "dio3_p" -> 3; nullopt for anything else.
auto lineIndex(const std::string& name) -> std::optional<int>;

// The samples the words hold (sum of count + 1).
auto samplesOf(const uint8_t* words, size_t bytes) -> uint64_t;

// Calls `change(sample, value)` for the first sample and then for every sample where a line changes
// (words of the same value in a row are one stretch).
auto forEachChange(const uint8_t* words, size_t bytes, const std::function<void(uint64_t sample, uint8_t value)>& change) -> void;

struct LineSummary {
    int first = 0;  // the level at the first sample
    int last = 0;   // at the last
    uint64_t rising = 0;
    uint64_t falling = 0;
    std::optional<uint64_t> firstEdge;  // sample of the first change
    std::optional<uint64_t> lastEdge;
    std::optional<uint64_t> firstRising;
    std::optional<uint64_t> lastRising;
    uint64_t highSamples = 0;
    // Samples per period from the rising edges (rising >= 2); nullopt otherwise.
    auto periodSamples() const -> std::optional<double>;
};

struct CaptureSummary {
    uint64_t samples = 0;
    std::array<LineSummary, kLines> lines{};
};

auto summarize(const uint8_t* words, size_t bytes) -> CaptureSummary;

// Value change dump: timescale 1 ps, time 0 = the first sample, the trigger as a comment and a
// marker wire "trigger" (1 from the trigger sample on). `put` gets the text in pieces.
auto writeVcd(const uint8_t* words, size_t bytes, double rateHz, uint64_t triggerSample, const std::string& comment,
              const std::function<void(const std::string&)>& put) -> void;

// CSV of the changes: time_s (from the trigger), sample, din0..din7; one row per change.
auto writeChangesCsv(const uint8_t* words, size_t bytes, double rateHz, uint64_t triggerSample, const std::function<void(const std::string&)>& put)
    -> void;

}  // namespace latool

#endif  // RP_LA_RLE_H
