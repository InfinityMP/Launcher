#include "core/system/Archive.h"

#include "core/platform/Paths.h"

#include <cstdio>
#include <memory>
#include <system_error>

#include <miniz.h>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace infinity::core::system {

namespace fs = std::filesystem;
namespace platform = core::platform;

namespace {

// The entry's path under dest, or empty when it must not be written: absolute, a drive, "..", an NTFS stream, a
// name Windows bends (a trailing dot or space), or outside strip.
fs::path SafeRelative(std::string name, const std::string &strip) {
    for (char &c : name)
        if (c == '\\') c = '/';
    if (!strip.empty()) {
        if (!name.starts_with(strip)) return {};
        name.erase(0, strip.size());
    }
    if (name.empty() || name.front() == '/' || name.find(':') != std::string::npos) return {};
    fs::path out;
    size_t start = 0;
    while (start <= name.size()) {
        size_t end = name.find('/', start);
        if (end == std::string::npos) end = name.size();
        const std::string part = name.substr(start, end - start);
        start = end + 1;
        if (part.empty() || part == ".") continue;
        if (part == ".." || part.back() == '.' || part.back() == ' ') return {};
        out /= platform::FromUtf8(part);
    }
    return out;
}

struct ZipReader {
    mz_zip_archive zip{};
    bool open = false;
    ~ZipReader() {
        if (open) mz_zip_reader_end(&zip);
    }
};

struct FileCloser {
    void operator()(std::FILE *f) const { std::fclose(f); }
};

std::FILE *OpenWrite(const fs::path &p) {
#if defined(_WIN32)
    return _wfopen(p.c_str(), L"wb");
#else
    return std::fopen(p.c_str(), "wb");
#endif
}

struct WriteState {
    std::FILE *file;
    uint64_t *bytes;
    const std::function<void(uint64_t)> *on_progress;
    const std::atomic<bool> *cancel;
};

size_t WriteChunk(void *opaque, mz_uint64, const void *data, size_t n) {
    auto *s = static_cast<WriteState *>(opaque);
    if (s->cancel->load()) return 0; // miniz stops on a short write
    if (std::fwrite(data, 1, n, s->file) != n) return 0;
    *s->bytes += n;
    if (*s->on_progress) (*s->on_progress)(*s->bytes);
    return n;
}

// "name/" when every entry is under that one folder, else "" (nothing to strip).
std::string CommonTopFolder(mz_zip_archive &zip, mz_uint count) {
    std::string top;
    for (mz_uint i = 0; i < count; ++i) {
        char name[1024];
        mz_zip_reader_get_filename(&zip, i, name, sizeof name);
        std::string entry(name);
        for (char &c : entry)
            if (c == '\\') c = '/';
        const auto slash = entry.find('/');
        if (slash == std::string::npos) return {};
        const std::string first = entry.substr(0, slash + 1);
        if (top.empty()) top = first;
        else if (first != top) return {};
    }
    return top;
}

} // namespace

std::optional<std::vector<ArchiveEntry>> ListArchive(const fs::path &archive, std::string *error) {
    ZipReader reader;
    const std::string archive_path = platform::ToUtf8(archive);
    if (!mz_zip_reader_init_file(&reader.zip, archive_path.c_str(), 0)) {
        if (error) *error = "not a zip file: " + archive_path;
        return std::nullopt;
    }
    reader.open = true;
    std::vector<ArchiveEntry> entries;
    const mz_uint count = mz_zip_reader_get_num_files(&reader.zip);
    entries.reserve(count);
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&reader.zip, i, &stat)) {
            if (error) *error = "a damaged entry";
            return std::nullopt;
        }
        ArchiveEntry e;
        e.name = stat.m_filename;
        for (char &c : e.name)
            if (c == '\\') c = '/';
        e.size = stat.m_uncomp_size;
        e.folder = stat.m_is_directory;
        e.link = ((stat.m_external_attr >> 16) & 0170000) == 0120000;
        entries.push_back(std::move(e));
    }
    return entries;
}

ExtractResult ExtractArchive(const fs::path &archive, const fs::path &dest, const std::string &strip_rule,
                             const std::function<void(uint64_t bytes)> &on_progress, const std::atomic<bool> &cancel) {
    ExtractResult result;
    ZipReader reader;
    const std::string archive_path = platform::ToUtf8(archive);
    if (!mz_zip_reader_init_file(&reader.zip, archive_path.c_str(), 0)) {
        result.error = "not a zip file: " + archive_path;
        return result;
    }
    reader.open = true;
    std::error_code ec;
    fs::create_directories(dest, ec);

    const mz_uint count = mz_zip_reader_get_num_files(&reader.zip);
    std::string strip = strip_rule;
    if (strip == "*/") strip = CommonTopFolder(reader.zip, count);
    for (mz_uint i = 0; i < count; ++i) {
        if (cancel.load()) {
            result.error = "cancelled";
            return result;
        }
        mz_zip_archive_file_stat stat;
        if (!mz_zip_reader_file_stat(&reader.zip, i, &stat)) {
            result.error = "a damaged entry";
            return result;
        }
        const fs::path relative = SafeRelative(stat.m_filename, strip);
        if (relative.empty()) {
            if (!strip.empty() && !std::string(stat.m_filename).starts_with(strip)) continue; // outside strip: skipped
            if (stat.m_is_directory && std::string(stat.m_filename) == strip) continue;
            result.error = std::string("an unsafe entry: ") + stat.m_filename;
            return result;
        }
        const fs::path target = dest / relative;
        if (stat.m_is_directory) {
            fs::create_directories(target, ec);
            continue;
        }
        // a symbolic link (Unix mode in the high bits of the external attributes) is never made
        const mz_uint32 unix_mode = stat.m_external_attr >> 16;
        if ((unix_mode & 0170000) == 0120000) {
            result.error = std::string("a link in the archive: ") + stat.m_filename;
            return result;
        }
        fs::create_directories(target.parent_path(), ec);
        fs::path part = target;
        part += ".part";
        {
            std::unique_ptr<std::FILE, FileCloser> out(OpenWrite(part));
            if (!out) {
                result.error = "cannot write " + platform::ToUtf8(target);
                return result;
            }
            WriteState state{out.get(), &result.bytes, &on_progress, &cancel};
            if (!mz_zip_reader_extract_to_callback(&reader.zip, i, WriteChunk, &state, 0)) {
                out.reset();
                fs::remove(part, ec);
                result.error = cancel.load() ? "cancelled" : "cannot unpack " + std::string(stat.m_filename) + " (disk full?)";
                return result;
            }
        }
        fs::rename(part, target, ec);
        if (ec) {
            result.error = "cannot write " + platform::ToUtf8(target) + ": " + ec.message();
            return result;
        }
#if !defined(_WIN32)
        if (unix_mode & 0111) ::chmod(target.c_str(), static_cast<mode_t>(unix_mode & 0777));
#endif
        ++result.files;
    }
    result.ok = true;
    return result;
}

} // namespace infinity::core::system
