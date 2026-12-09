/**
 * @brief Data files of the console tools: sha256, --out, atomic files, TCP, BIN and CSV.
 *
 * (c) Red Pitaya  http://www.redpitaya.com
 */

#include "rp-cli/files.h"

#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <climits>
#include <cstring>
#include <filesystem>

#include <openssl/evp.h>

#include "bin_lib/bin_format.h"
#include "rp-cli/error.h"
#include "rp-cli/lint.h"

namespace rp::cli::files {

namespace fs = std::filesystem;

namespace {

auto obj(std::initializer_list<std::pair<const char*, Json>> items) -> Json {
    Json j = Json::object();
    for (const auto& [key, value] : items) {
        j[key] = value;
    }
    return j;
}

}  // namespace

// ---------------------------------------------------------------- sha256

// OpenSSL (libcrypto is in the OS image, the updater links it too): its ARM assembly hashes twice
// as fast as C on the Cortex-A9 (38 MB/s against 17).
Sha256::Sha256() : m_ctx(EVP_MD_CTX_new()) {
    if (m_ctx == nullptr || EVP_DigestInit_ex(m_ctx, EVP_sha256(), nullptr) != 1) {
        fail(Exit::Internal, "OpenSSL: no SHA-256");
    }
}

Sha256::~Sha256() {
    EVP_MD_CTX_free(m_ctx);
}

auto Sha256::update(const void* data, size_t size) -> void {
    EVP_DigestUpdate(m_ctx, data, size);
}

auto Sha256::hex() -> std::string {
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int n = 0;
    EVP_DigestFinal_ex(m_ctx, md, &n);
    EVP_DigestInit_ex(m_ctx, EVP_sha256(), nullptr);
    static const char* digits = "0123456789abcdef";
    std::string out;
    out.reserve(2 * n);
    for (unsigned int i = 0; i < n; ++i) {
        out.push_back(digits[md[i] >> 4]);
        out.push_back(digits[md[i] & 0xf]);
    }
    return out;
}

auto sha256Hex(std::string_view data) -> std::string {
    Sha256 s;
    s.update(data.data(), data.size());
    return s.hex();
}

auto sha256File(const std::string& path) -> std::string {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        fail(Exit::Io, "cannot read " + path + ": " + std::strerror(errno), obj({{"path", path}}));
    }
    Sha256 s;
    std::vector<uint8_t> buf(1 << 20);
    for (;;) {
        const ssize_t n = ::read(fd, buf.data(), buf.size());
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0) {
            const int e = errno;
            ::close(fd);
            fail(Exit::Io, "cannot read " + path + ": " + std::strerror(e), obj({{"path", path}}));
        }
        if (n == 0) {
            break;
        }
        s.update(buf.data(), static_cast<size_t>(n));
    }
    ::close(fd);
    return s.hex();
}

// ---------------------------------------------------------------- the table

auto formatName(Format format) -> const char* {
    switch (format) {
        case Format::Bin:
            return "bin";
        case Format::Csv:
            return "csv";
        case Format::Rle:
            return "rle";
        case Format::Vcd:
            return "vcd";
        case Format::BinFreq:
            return "bin_freq";
    }
    return "?";
}

namespace {

auto declareFields(ToolSpec& spec, const std::string& action, OutputDecl& d) -> void {
    const auto f = [&](const char* name, FieldType type, const char* help) {
        auto decl = spec.field(std::string("files[].") + name, type, help);
        if (!action.empty()) {
            decl.action(action);
        }
        return decl;
    };
    d.path = f("path", FieldType::String, "The file on the board (absolute path) or tcp://HOST:PORT; files is empty without --out");
    d.format = f("format", FieldType::String, "bin (the BIN stream file of rpsa_client) or csv");
    d.sizeBytes = f("size_bytes", FieldType::UInt, "Bytes written or sent").unit("B");
    d.sha256 = f("sha256", FieldType::String, "SHA-256 of the bytes, 64 hex digits (as sha256sum); null without --sha256").nullable();
}

}  // namespace

auto addOutputOptions(ToolSpec& spec, std::vector<Format> formats, const std::string& action) -> OutputDecl {
    if (formats.empty()) {
        formats = {Format::Bin};
    }
    std::vector<std::string> names;
    for (const Format f : formats) {
        names.emplace_back(formatName(f));
    }
    std::string list;
    for (size_t i = 0; i < names.size(); ++i) {
        list += (i == 0 ? "" : ", ") + names[i];
    }
    spec.option("out")
        .type(Type::Path)
        .valueName("PATH|tcp://HOST:PORT")
        .group("Output")
        .kind(Kind::Configure)
        .help("Write the data to this file on the board (whole or not at all), or send it to a host: tcp://HOST:PORT. "
              "Without it the result has only the summary");
    spec.option("format")
        .type(Type::Enum)
        .choices(names)
        .group("Output")
        .requiresOption("out")
        .help("Format of --out (" + list + "); by default from the extension, else " + names.front());
    spec.option("force").group("Output").requiresOption("out").kind(Kind::Configure).help("Replace a file that is there");
    spec.option("sha256").group("Output").requiresOption("out").help("Compute the SHA-256 of the data (files[].sha256; slower: 38 MB/s on the board)");

    OutputDecl d;
    d.formats = std::move(formats);
    declareFields(spec, action, d);
    return d;
}

auto addOutputFields(ToolSpec& spec, const OutputDecl& options, const std::string& action) -> OutputDecl {
    OutputDecl d;
    d.formats = options.formats;
    declareFields(spec, action, d);
    return d;
}

namespace {

auto lower(std::string s) -> std::string {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// the file extension of a format: bin_freq is a BIN file
auto extensionOf(Format f) -> std::string { return f == Format::BinFreq ? ".bin" : std::string(".") + formatName(f); }

auto formatOfExtension(const std::string& path, const std::vector<Format>& formats) -> std::optional<Format> {
    const std::string ext = lower(fs::path(path).extension().string());
    for (const Format f : formats) {
        if (ext == extensionOf(f)) {
            return f;
        }
    }
    return std::nullopt;
}

auto formatByName(const std::string& name, const std::vector<Format>& formats) -> Format {
    for (const Format f : formats) {
        if (name == formatName(f)) {
            return f;
        }
    }
    return formats.front();
}

}  // namespace

auto outputTarget(const Values& values, const OutputDecl& decl) -> std::optional<Target> {
    if (!values.isExplicit("out")) {
        return std::nullopt;
    }
    Target t;
    const auto out = values.get<std::string>("out");
    t.force = values.isExplicit("force");
    t.sha256 = values.isExplicit("sha256");
    const bool formatGiven = values.isExplicit("format");
    if (formatGiven) {
        t.format = formatByName(values.get<std::string>("format"), decl.formats);
    }
    if (out.rfind("tcp://", 0) == 0) {
        t.kind = Target::Kind::Tcp;
        const std::string hp = out.substr(6);
        const auto colon = hp.rfind(':');
        unsigned port = 0;
        const char* begin = colon == std::string::npos ? nullptr : hp.data() + colon + 1;
        const auto parsed = begin == nullptr ? std::from_chars_result{nullptr, std::errc::invalid_argument} : std::from_chars(begin, hp.data() + hp.size(), port);
        std::string host = colon == std::string::npos ? std::string() : hp.substr(0, colon);
        if (host.size() >= 2 && host.front() == '[' && host.back() == ']') {
            host = host.substr(1, host.size() - 2);  // [::1]
        }
        if (host.empty() || parsed.ec != std::errc() || parsed.ptr != hp.data() + hp.size() || port == 0 || port > 65535) {
            fail(Exit::Param, "--out " + out + " is not tcp://HOST:PORT", obj({{"option", "out"}, {"value", out}}),
                 "give the host and the port of the receiver: tcp://192.168.1.10:9000");
        }
        if (t.force) {
            fail(Exit::Param, "--force is for a file, not for tcp://", obj({{"option", "force"}}), "leave --force out");
        }
        t.host = host;
        t.port = static_cast<uint16_t>(port);
        t.path = out;
        if (!formatGiven) {
            t.format = decl.formats.front();
        }
        return t;
    }
    if (out.empty()) {
        fail(Exit::Param, "--out is empty", obj({{"option", "out"}}), "give a file name: --out /root/capture.bin");
    }
    std::error_code ec;
    t.path = fs::absolute(fs::path(out), ec).lexically_normal().string();
    if (ec) {
        t.path = out;
    }
    const auto byExt = formatOfExtension(t.path, decl.formats);
    if (!formatGiven) {
        t.format = byExt.value_or(decl.formats.front());
    } else if (!fs::path(t.path).extension().empty() && byExt && extensionOf(*byExt) != extensionOf(t.format)) {
        fail(Exit::Param, std::string("--out ") + out + " has the extension of " + formatName(*byExt) + ", --format is " + formatName(t.format),
             obj({{"option", "format"}, {"value", formatName(t.format)}}), "make the extension and --format agree");
    }
    return t;
}

// ---------------------------------------------------------------- sinks

Sink::Sink(Target target) : m_target(std::move(target)), m_sha(m_target.sha256 ? std::make_unique<Sha256>() : nullptr) {}

auto Sink::write(const void* data, size_t size) -> void {
    checkInterrupted();
    if (m_committed) {
        fail(Exit::Internal, "write after commit to " + m_target.path);
    }
    if (size == 0) {
        return;
    }
    writeRaw(static_cast<const uint8_t*>(data), size);
    if (m_sha) {
        m_sha->update(data, size);
    }
    m_bytes += size;
}

auto Sink::commit() -> FileInfo {
    if (m_committed) {
        fail(Exit::Internal, "a second commit of " + m_target.path);
    }
    finish();
    m_committed = true;
    return FileInfo{m_target.path, m_target.format, m_bytes, m_sha ? std::optional<std::string>(m_sha->hex()) : std::nullopt};
}

namespace {

constexpr uint64_t kSpareBytes = 1u << 20;

auto human(uint64_t bytes) -> std::string {
    char buf[32];
    if (bytes >= (1ull << 30)) {
        std::snprintf(buf, sizeof(buf), "%.1f GiB", static_cast<double>(bytes) / (1ull << 30));
    } else if (bytes >= (1ull << 20)) {
        std::snprintf(buf, sizeof(buf), "%.1f MiB", static_cast<double>(bytes) / (1ull << 20));
    } else if (bytes >= 1024) {
        std::snprintf(buf, sizeof(buf), "%.1f KiB", static_cast<double>(bytes) / 1024);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

auto mountPoint(const fs::path& dir) -> std::string {
    struct stat st {};
    if (::stat(dir.c_str(), &st) != 0) {
        return dir.string();
    }
    fs::path p = dir;
    while (p.has_parent_path() && p.parent_path() != p) {
        struct stat up {};
        if (::stat(p.parent_path().c_str(), &up) != 0 || up.st_dev != st.st_dev) {
            break;
        }
        p = p.parent_path();
    }
    return p.string();
}

auto ioRemedy(const fs::path& dir) -> std::string {
    const std::string d = dir.string();
    if (d == "/opt/redpitaya" || d.rfind("/opt/redpitaya/", 0) == 0) {
        return "/opt/redpitaya is read-only: write to /root or /tmp";
    }
    return "write to another directory (/root, /tmp)";
}

class FileSink final : public Sink {
   public:
    FileSink(Target target, uint64_t expected) : Sink(std::move(target)) {
        const fs::path path(this->target().path);
        const fs::path dir = path.parent_path().empty() ? fs::path(".") : path.parent_path();
        const std::string name = path.filename().string();
        const Json where = obj({{"path", this->target().path}});
        if (name.empty() || name == "." || name == "..") {
            fail(Exit::Param, "--out " + this->target().path + " is a directory, not a file name", where, "add a file name: --out /root/capture.bin");
        }
        struct stat ds {};
        if (::stat(dir.c_str(), &ds) != 0 || !S_ISDIR(ds.st_mode)) {
            fail(Exit::Param, "the directory " + dir.string() + " does not exist", where, "create it first or give another path");
        }
        struct stat fsb {};
        if (::stat(path.c_str(), &fsb) == 0) {
            if (S_ISDIR(fsb.st_mode)) {
                fail(Exit::Param, this->target().path + " is a directory", where, "add a file name: --out " + this->target().path + "/capture.bin");
            }
            if (!S_ISREG(fsb.st_mode)) {
                fail(Exit::Param, this->target().path + " is not a regular file", where, "give the path of a file");
            }
            if (!this->target().force) {
                fail(Exit::Param, this->target().path + " exists", where, "add --force to replace it, or give another name");
            }
        }
        struct statvfs vs {};
        if (::statvfs(dir.c_str(), &vs) == 0) {
            const uint64_t avail = static_cast<uint64_t>(vs.f_bavail) * vs.f_frsize;
            if (avail < expected + kSpareBytes) {
                fail(Exit::Io, "not enough space: " + human(expected) + " needed, " + human(avail) + " free on " + mountPoint(dir),
                     obj({{"path", this->target().path}, {"needed_bytes", expected}, {"free_bytes", avail}}),
                     "free space, write to another file system, or capture fewer samples");
            }
        }
        m_dir = dir.string();
        m_temp = (dir / ("." + name + ".part." + std::to_string(::getpid()))).string();
        m_fd = ::open(m_temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (m_fd < 0) {
            const int e = errno;
            fail(Exit::Io, "cannot write to " + dir.string() + ": " + std::strerror(e), where, ioRemedy(dir));
        }
        m_slot = detail::registerTempPath(m_temp);
    }

    ~FileSink() override {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
        if (!committed()) {
            ::unlink(m_temp.c_str());
        }
        detail::unregisterTempPath(m_slot);
    }

   protected:
    auto writeRaw(const uint8_t* data, size_t size) -> void override {
        while (size > 0) {
            const ssize_t n = ::write(m_fd, data, size);
            if (n < 0 && errno == EINTR) {
                checkInterrupted();
                continue;
            }
            if (n <= 0) {
                const int e = n < 0 ? errno : ENOSPC;
                fail(Exit::Io, "cannot write " + target().path + " after " + human(bytes()) + ": " + std::strerror(e),
                     obj({{"path", target().path}, {"written_bytes", bytes()}}),
                     e == ENOSPC || e == EFBIG || e == EDQUOT ? "free space or capture fewer samples" : ioRemedy(fs::path(m_dir)));
            }
            data += n;
            size -= static_cast<size_t>(n);
        }
    }

    auto finish() -> void override {
        const Json where = obj({{"path", target().path}});
        if (::fsync(m_fd) != 0) {
            const int e = errno;
            fail(Exit::Io, "cannot write " + target().path + ": " + std::strerror(e), where, ioRemedy(fs::path(m_dir)));
        }
        if (::close(m_fd) != 0) {
            m_fd = -1;
            const int e = errno;
            fail(Exit::Io, "cannot write " + target().path + ": " + std::strerror(e), where, ioRemedy(fs::path(m_dir)));
        }
        m_fd = -1;
        if (target().force) {
            if (::rename(m_temp.c_str(), target().path.c_str()) != 0) {
                const int e = errno;
                fail(Exit::Io, "cannot rename to " + target().path + ": " + std::strerror(e), where, ioRemedy(fs::path(m_dir)));
            }
        } else {
            // never replace a file that appeared meanwhile
            if (::link(m_temp.c_str(), target().path.c_str()) != 0) {
                const int e = errno;
                if (e == EEXIST) {
                    fail(Exit::Param, target().path + " appeared while the data was written", where, "add --force to replace it, or give another name");
                }
                fail(Exit::Io, "cannot create " + target().path + ": " + std::strerror(e), where, ioRemedy(fs::path(m_dir)));
            }
            ::unlink(m_temp.c_str());
        }
        const int dfd = ::open(m_dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dfd >= 0) {
            ::fsync(dfd);
            ::close(dfd);
        }
    }

   private:
    std::string m_dir;
    std::string m_temp;
    int m_fd = -1;
    int m_slot = -1;
};

class TcpSink final : public Sink {
   public:
    TcpSink(Target target, std::chrono::milliseconds timeout) : Sink(std::move(target)) {
        const Json where = obj({{"address", this->target().path}});
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* list = nullptr;
        const int rc = ::getaddrinfo(this->target().host.c_str(), std::to_string(this->target().port).c_str(), &hints, &list);
        if (rc != 0) {
            fail(Exit::Io, "cannot resolve " + this->target().host + ": " + ::gai_strerror(rc), where, "give the address of the host as an IP address");
        }
        std::string last = "no address";
        const Deadline deadline = Deadline::after(timeout);
        for (addrinfo* a = list; a != nullptr && m_fd < 0; a = a->ai_next) {
            const int fd = ::socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, a->ai_protocol);
            if (fd < 0) {
                last = std::strerror(errno);
                continue;
            }
            int err = ::connect(fd, a->ai_addr, a->ai_addrlen) == 0 ? 0 : errno;
            if (err == EINPROGRESS) {
                err = ETIMEDOUT;
                while (!deadline.expired()) {
                    checkInterrupted();
                    pollfd p{fd, POLLOUT, 0};
                    const int ms = static_cast<int>(std::min<int64_t>(100, std::chrono::duration_cast<std::chrono::milliseconds>(deadline.remaining()).count() + 1));
                    if (::poll(&p, 1, ms) > 0) {
                        socklen_t len = sizeof(err);
                        ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
                        break;
                    }
                }
            }
            if (err == 0) {
                ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) & ~O_NONBLOCK);
                m_fd = fd;
            } else {
                last = std::strerror(err);
                ::close(fd);
            }
        }
        ::freeaddrinfo(list);
        if (m_fd < 0) {
            fail(Exit::Io, "cannot connect to " + this->target().path + ": " + last, where, "start the receiver on the host first (it listens on the port)");
        }
    }

    ~TcpSink() override {
        if (m_fd >= 0) {
            ::close(m_fd);
        }
    }

   protected:
    auto writeRaw(const uint8_t* data, size_t size) -> void override {
        while (size > 0) {
            const ssize_t n = ::send(m_fd, data, size, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) {
                checkInterrupted();
                continue;
            }
            if (n <= 0) {
                const int e = errno;
                fail(Exit::Io, "the receiver " + target().path + " stopped taking data after " + human(bytes()) + ": " + std::strerror(e),
                     obj({{"address", target().path}, {"sent_bytes", bytes()}}), "check the receiver on the host");
            }
            data += n;
            size -= static_cast<size_t>(n);
        }
    }

    auto finish() -> void override {
        // the receiver has all of it once it closes its side
        ::shutdown(m_fd, SHUT_WR);
        const Deadline deadline = Deadline::after(std::chrono::seconds(10));
        char buf[256];
        while (!deadline.expired()) {
            checkInterrupted();
            pollfd p{m_fd, POLLIN, 0};
            if (::poll(&p, 1, 100) <= 0) {
                continue;
            }
            const ssize_t n = ::recv(m_fd, buf, sizeof(buf), 0);
            if (n == 0 || (n < 0 && errno != EINTR)) {
                ::close(m_fd);
                m_fd = -1;
                return;
            }
        }
        fail(Exit::Io, "the receiver " + target().path + " did not close the connection within 10 s after the data", obj({{"address", target().path}}),
             "the receiver should close the connection at the end of the data");
    }

   private:
    int m_fd = -1;
};

}  // namespace

auto Sink::open(const Target& target, uint64_t expectedBytes, std::chrono::milliseconds connectTimeout) -> std::unique_ptr<Sink> {
    if (target.kind == Target::Kind::Tcp) {
        return std::make_unique<TcpSink>(target, connectTimeout);
    }
    return std::make_unique<FileSink>(target, expectedBytes);
}

// ---------------------------------------------------------------- BIN

BinWriter::BinWriter(Sink& sink, const bin_lib::FileInfo& info, uint32_t maxBlockBytes) : m_sink(sink), m_info(info), m_maxBlock(std::max<uint32_t>(maxBlockBytes, 8)) {
    const auto header = bin_lib::fileHeader(m_info);
    m_sink.write(header.data(), header.size());
}

auto BinWriter::append(uint8_t channel, const void* data, uint64_t samples, uint64_t lost, uint32_t triggerCount, uint64_t wait) -> void {
    if (channel >= m_info.channels.size()) {
        fail(Exit::Internal, "BIN: channel index " + std::to_string(channel) + " of " + std::to_string(m_info.channels.size()));
    }
    const uint32_t bytesPerSample = bin_lib::sampleBytes(m_info.channels[channel].type);
    if (bytesPerSample == 0) {
        fail(Exit::Internal, "BIN: a channel of unknown sample type");
    }
    const uint64_t perBlock = std::max<uint64_t>(1, m_maxBlock / bytesPerSample);
    const auto* p = static_cast<const uint8_t*>(data);
    static const uint8_t pad[8] = {};
    do {
        const uint64_t n = std::min(samples, perBlock);
        const uint32_t size = static_cast<uint32_t>(n * bytesPerSample);
        bin_lib::BlockHeader h;
        std::memset(&h, 0, sizeof(h));
        h.magic = bin_lib::BLOCK_MAGIC;
        h.channel = channel;
        h.dataSize = size;
        h.triggerCount = triggerCount;
        h.samples = n;
        h.lost = lost;
        h.wait = wait;
        h.position = m_line.next(channel, lost, wait, n);
        m_sink.write(&h, sizeof(h));
        m_sink.write(p, size);
        m_sink.write(pad, bin_lib::padded(size) - size);
        p += size;
        samples -= n;
        lost = 0;
        wait = 0;
    } while (samples > 0);
}

// ---------------------------------------------------------------- CSV

auto csvColumnName(const std::string& name, const std::string& unit) -> std::string {
    if (unit.empty()) {
        return name;
    }
    const char* suffix = unitSuffix(unit);
    return name + "_" + (suffix != nullptr ? std::string(suffix) : lower(unit));
}

CsvWriter::CsvWriter(Sink& sink, std::vector<Column> columns) : m_sink(sink), m_columns(columns.size()) {
    std::string head;
    for (size_t i = 0; i < columns.size(); ++i) {
        head += (i == 0 ? "" : ",") + csvColumnName(columns[i].name, columns[i].unit);
    }
    head += "\n";
    m_sink.write(head.data(), head.size());
    m_buf.reserve(1 << 16);
}

CsvWriter::~CsvWriter() = default;  // rows not flushed belong to a file that is not committed

auto CsvWriter::row(const double* values, size_t count) -> void {
    if (count != m_columns) {
        fail(Exit::Internal, "CSV: a row of " + std::to_string(count) + " values for " + std::to_string(m_columns) + " columns");
    }
    char num[40];
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) {
            m_buf.push_back(',');
        }
        const auto r = std::to_chars(num, num + sizeof(num), values[i], std::chars_format::general, 9);
        m_buf.append(num, r.ptr);
    }
    m_buf.push_back('\n');
    if (m_buf.size() >= (1 << 16) - 512) {
        flush();
    }
}

auto CsvWriter::row(std::initializer_list<double> values) -> void {
    row(values.begin(), values.size());
}

auto CsvWriter::flush() -> void {
    if (!m_buf.empty()) {
        m_sink.write(m_buf.data(), m_buf.size());
        m_buf.clear();
    }
}

// ---------------------------------------------------------------- result

FileList::FileList(Output& out, const OutputDecl& decl) : m_out(out), m_decl(decl) {
    if (m_out.isJson()) {
        m_out.result()["files"] = Json::array();
    }
}

auto FileList::add(const FileInfo& info) -> void {
    const size_t i = m_count++;
    m_out.set(m_decl.path, {i}, info.path);
    m_out.set(m_decl.format, {i}, formatName(info.format));
    m_out.set(m_decl.sizeBytes, {i}, info.sizeBytes);
    m_out.set(m_decl.sha256, {i}, info.sha256 ? Json(*info.sha256) : Json());
}

}  // namespace rp::cli::files
