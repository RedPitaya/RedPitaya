/**
 * @brief The waveform of --arb-file: CSV (one value in volts per line) or BIN v1 (the first channel,
 * in volts by its scale).
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef GEN_ARB_FILE_H
#define GEN_ARB_FILE_H

#include <string>
#include <vector>

namespace gentool {

// The samples in volts. E_IO if the file can not be read; E_PARAM if it has no samples, a value
// that is not a number, more than one column, or BIN samples without a scale to volts; E_RANGE
// with more than `maxSamples` samples.
auto readArbFile(const std::string& path, size_t maxSamples) -> std::vector<float>;

// The waveform for librp (rp_GenArbWaveform takes -1..1) and its amplitude (the largest |volts|).
// E_PARAM if every sample is 0.
struct ArbShape {
    std::vector<float> normalized;
    double peakV = 0;
};
auto normalize(const std::vector<float>& volts) -> ArbShape;

}  // namespace gentool

#endif  // GEN_ARB_FILE_H
