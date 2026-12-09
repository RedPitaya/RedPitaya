/**
 * @brief Data of a console tool that does not fit the JSON result: written in pieces to a file
 *        on the board or sent to a host over TCP; its sha256 with --sha256.
 *
 *   // the table: --out PATH|tcp://HOST:PORT, --format, --force; the fields files[] of the result
 *   const auto files = files::addOutputOptions(spec, {Format::Bin, Format::Csv});
 *
 *   // the body: every check before the capture starts (path, an existing file, free space)
 *   files::FileList list(out, files);                       // "files": [] without --out
 *   if (const auto target = files::outputTarget(values, files)) {
 *       auto sink = files::Sink::open(*target, expectedBytes);
 *       files::BinWriter bin(*sink, info);                  // or CsvWriter
 *       bin.append(0, data, samples);                       // any number of times
 *       list.add(sink->commit());                           // the file appears only now
 *   }
 *
 * A file is written next to its name as ".<name>.part.<pid>" and renamed at commit(): it is there
 * whole or not at all. A Sink that is not committed (an error, E_INTERRUPTED) removes it; the
 * second signal (hard exit) removes it too. Without --force an existing file is E_PARAM, also
 * when it appears during the capture.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */
#ifndef RP_CLI_FILES_H
#define RP_CLI_FILES_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bin_lib/bin_file.h"
#include "rp-cli/output.h"
#include "rp-cli/parse.h"
#include "rp-cli/spec.h"
#include "rp-cli/wait.h"

struct evp_md_ctx_st;  // OpenSSL EVP_MD_CTX

namespace rp::cli::files {

// ---- sha256 (OpenSSL)

class Sha256 {
   public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    auto operator=(const Sha256&) -> Sha256& = delete;
    auto update(const void* data, size_t size) -> void;
    // The digest as 64 lowercase hex digits; the object starts over afterwards.
    auto hex() -> std::string;

   private:
    evp_md_ctx_st* m_ctx;
};

auto sha256Hex(std::string_view data) -> std::string;
// E_IO if the file can not be read.
auto sha256File(const std::string& path) -> std::string;

// ---- the table

// Bin: BIN v1 of the streaming server; Csv; Rle: the logic analyzer words as captured (a byte count-1,
// a byte of 8 lines), the file of la_pro; Vcd: value change dump (PulseView, GTKWave).
// BinFreq: a BIN file whose first channel is a column of its own (e.g. the frequencies of a
// spectrum), so the file reads without the result; its file extension is .bin as well
enum class Format { Bin, Csv, Rle, Vcd, BinFreq };
auto formatName(Format format) -> const char*;  // "bin", "csv", "rle", "vcd", "bin_freq"

// The options and the result fields of a tool that writes data.
struct OutputDecl {
    std::vector<Format> formats;
    FieldRef path, format, sizeBytes, sha256;
};

// --out PATH|tcp://HOST:PORT (no short form: -o is taken by old tools), --format (the formats;
// by default from the extension of PATH, else the first), --force; the fields files[].path,
// .format, .size_bytes, .sha256, returned by `action` ("" every action). --sha256 asks for the
// hash (null without it): it costs CPU (38 MB/s on the A9), the copy is checked by size_bytes,
// ssh and TCP already.
auto addOutputOptions(ToolSpec& spec, std::vector<Format> formats, const std::string& action = {}) -> OutputDecl;
// The files[] fields once more for another action that writes data with the same options.
auto addOutputFields(ToolSpec& spec, const OutputDecl& options, const std::string& action) -> OutputDecl;

// Where the data goes.
struct Target {
    enum class Kind { File, Tcp };
    Kind kind = Kind::File;
    std::string path;  // File: absolute; Tcp: "tcp://HOST:PORT"
    std::string host;  // Tcp
    uint16_t port = 0;  // Tcp
    Format format = Format::Bin;
    bool force = false;
    bool sha256 = false;  // --sha256
};

// nullopt without --out. E_PARAM: a tcp:// address without a port, an extension that is not the
// --format, --force with tcp://.
auto outputTarget(const Values& values, const OutputDecl& decl) -> std::optional<Target>;

// ---- writing

struct FileInfo {
    std::string path;
    Format format = Format::Bin;
    uint64_t sizeBytes = 0;
    std::optional<std::string> sha256;  // with Target::sha256
};

class Sink {
   public:
    // Checks and opens, before the tool starts its capture:
    //  file: the directory exists (E_PARAM), the name is not a directory or a device (E_PARAM), an
    //  existing file needs force (E_PARAM), expectedBytes + 1 MiB are free (E_IO), the directory is
    //  writable (E_IO, read-only /opt/redpitaya named);
    //  tcp: connects within connectTimeout (E_IO: refused, unreachable, no answer).
    static auto open(const Target& target, uint64_t expectedBytes, std::chrono::milliseconds connectTimeout = std::chrono::seconds(5)) -> std::unique_ptr<Sink>;
    virtual ~Sink() = default;
    Sink(const Sink&) = delete;
    auto operator=(const Sink&) -> Sink& = delete;

    // All of it or E_IO (disk full, receiver gone); E_INTERRUPTED once a signal asked to stop.
    auto write(const void* data, size_t size) -> void;
    // file: fsync, rename (link without force), fsync of the directory;
    // tcp: shutdown, then waits up to 10 s for the receiver to close.
    auto commit() -> FileInfo;

    auto target() const -> const Target& { return m_target; }
    auto bytes() const -> uint64_t { return m_bytes; }
    auto committed() const -> bool { return m_committed; }

   protected:
    explicit Sink(Target target);
    virtual auto writeRaw(const uint8_t* data, size_t size) -> void = 0;
    virtual auto finish() -> void = 0;

   private:
    Target m_target;
    std::unique_ptr<Sha256> m_sha;  // with Target::sha256
    uint64_t m_bytes = 0;
    bool m_committed = false;
};

// The BIN stream file of the streaming server (bin_lib, version 1): the header at once, then
// blocks. A file of one capture holds one block per channel (longer data is split into blocks of
// at most maxBlockBytes, each with its position on the time line).
class BinWriter {
   public:
    BinWriter(Sink& sink, const bin_lib::FileInfo& info, uint32_t maxBlockBytes = 16u << 20);
    // `samples` samples of the channel (index in info.channels) of its sample type; lost: missed
    // right before them; wait: not recorded before them on purpose (between the captures of a
    // series), both on the time line of the file.
    auto append(uint8_t channel, const void* data, uint64_t samples, uint64_t lost = 0, uint32_t triggerCount = 0, uint64_t wait = 0) -> void;

   private:
    Sink& m_sink;
    bin_lib::FileInfo m_info;
    bin_lib::Timeline m_line;
    uint32_t m_maxBlock;
};

// CSV: a head of the column names with their unit suffixes ("time_s,ch1_v"), comma, a dot as the
// decimal sign whatever the locale, 9 significant digits, "\n". Rows are buffered.
class CsvWriter {
   public:
    struct Column {
        std::string name;  // "ch1"
        std::string unit;  // "V": the name gets "_v"; "" none
    };
    CsvWriter(Sink& sink, std::vector<Column> columns);
    ~CsvWriter();
    CsvWriter(const CsvWriter&) = delete;
    auto operator=(const CsvWriter&) -> CsvWriter& = delete;
    auto row(const double* values, size_t count) -> void;  // count == columns
    auto row(std::initializer_list<double> values) -> void;
    auto flush() -> void;  // commit() of the sink after it

   private:
    Sink& m_sink;
    size_t m_columns;
    std::string m_buf;
};

// The column name of a value with a unit: "ch1" + "V" -> "ch1_v" (the suffixes of the field names).
auto csvColumnName(const std::string& name, const std::string& unit) -> std::string;

// The files[] of the result: empty without --out.
class FileList {
   public:
    FileList(Output& out, const OutputDecl& decl);
    auto add(const FileInfo& info) -> void;

   private:
    Output& m_out;
    const OutputDecl& m_decl;
    size_t m_count = 0;
};

}  // namespace rp::cli::files

#endif  // RP_CLI_FILES_H
