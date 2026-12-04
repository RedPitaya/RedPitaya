/**
 * @brief The option table and the result fields of rp-la.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#ifndef RP_LA_SPEC_H
#define RP_LA_SPEC_H

#include <string>
#include <utility>
#include <vector>

#include "rp-cli/board.h"
#include "rp-cli/files.h"
#include "rp-cli/spec.h"

namespace latool {

using rp::cli::FieldRef;

// lines[]: the summary of every line.
struct LineFields {
    FieldRef line, pin, first, last, rising, falling, firstEdgeS, lastEdgeS, frequencyHz, dutyPct;
};

// decoders[]: what a decoder found, with its first packets.
struct DecoderFields {
    FieldRef name, settings, packets, errors, pTimeS, pDurationS, pLine, pAnnotation, pValue, pBits, pError;
};

struct La {
    explicit La(rp::cli::ToolSpec s) : spec(std::move(s)) {}
    rp::cli::ToolSpec spec;
    rp::cli::files::OutputDecl out;  // --out: rle, vcd, csv; files[] of capture (also the --decoded-out file)
    rp::cli::files::OutputDecl decodeOut;  // files[] of decode_file
    // capture
    FieldRef rateHz, decimation, preSamples, postSamples, samples, words, triggerSample, trigger, triggeredBy, mode, waitedS, durationS, image, loadedImage;
    LineFields lines;
    DecoderFields decoders;
    // decode_file
    FieldRef fileRateHz, fileSamples, fileWords;
    DecoderFields fileDecoders;
    // status
    FieldRef stImage, stReady, stBusyBy, stLogicImage;
    // restore_fpga
    FieldRef rsImage, rsPrevious;
};

auto makeLa(const rp::cli::board::Context& ctx) -> La;

constexpr uint32_t kMaxDecimation = 1024;          // what la_pro offers and the regress checks
constexpr uint64_t kMaxSide = (1ull << 26) - 1;    // pre and post trigger samples (RP_LA_ACQ_CFG_TRIG_MAX)
constexpr size_t kFirstPackets = 20;               // packets of a decoder in the result

}  // namespace latool

#endif  // RP_LA_SPEC_H
