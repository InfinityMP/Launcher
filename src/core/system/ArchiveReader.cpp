// IArchiveReader on libarchive: ZIP (Deflate, LZMA, XZ, stored), RAR 4 and 5, 7z (LZMA, LZMA2, PPMd, Deflate, BCJ,
// BCJ2, ARM64). Only the format the first bytes name is switched on, so a file is read as what it is.
#include "core/system/Archive.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <vector>

#include <archive.h>
#include <archive_entry.h>

#include "core/platform/Paths.h"

#if !defined(_WIN32)
#include <locale.h>
#endif

namespace infinity::core::system {

namespace fs = std::filesystem;
namespace platform = core::platform;

namespace {

constexpr unsigned char kZip[] = {'P', 'K', 3, 4}, kZipEmpty[] = {'P', 'K', 5, 6}, kZipSplit[] = {'P', 'K', 7, 8};
constexpr unsigned char kRar4[] = {'R', 'a', 'r', '!', 0x1A, 7, 0}, kRar5[] = {'R', 'a', 'r', '!', 0x1A, 7, 1, 0};
constexpr unsigned char k7z[] = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C};

template <size_t N> bool StartsWith(std::span<const unsigned char> head, const unsigned char (&magic)[N]) {
    return head.size() >= N && std::equal(magic, magic + N, head.begin());
}

std::vector<unsigned char> Head(const fs::path &file, size_t n) {
    std::ifstream in(file, std::ios::binary);
    std::vector<unsigned char> head(n);
    in.read(reinterpret_cast<char *>(head.data()), static_cast<std::streamsize>(n));
    head.resize(static_cast<size_t>(std::max<std::streamsize>(in.gcount(), 0)));
    return head;
}

// A RAR 5 variable-length integer at pos (moved past it); nullopt past the end.
std::optional<uint64_t> Vint(std::span<const unsigned char> b, size_t &pos) {
    uint64_t v = 0;
    for (unsigned shift = 0; pos < b.size() && shift < 64; shift += 7) {
        const unsigned char c = b[pos++];
        v |= static_cast<uint64_t>(c & 0x7F) << shift;
        if (!(c & 0x80)) return v;
    }
    return std::nullopt;
}

// The archive is one volume of several: its main header says so (RAR), it starts with the split marker (ZIP), or it
// is named like the parts 7-Zip splits into (".7z.001").
bool OneOfVolumes(std::span<const unsigned char> head, ArchiveFormat format, const fs::path &file) {
    if (StartsWith(head, kZipSplit)) return true;
    if (StartsWith(head, kRar5)) {
        size_t pos = sizeof kRar5 + 4; // the header's CRC32
        const auto size = Vint(head, pos), type = Vint(head, pos), flags = Vint(head, pos);
        if (!size || !type || !flags || *type != 1) return false; // 1: the main archive header
        if ((*flags & 1) && !Vint(head, pos)) return false;          // its extra area's size
        if ((*flags & 2) && !Vint(head, pos)) return false;          // its data's size
        const auto archive_flags = Vint(head, pos);
        return archive_flags && (*archive_flags & 1);
    }
    if (StartsWith(head, kRar4)) {
        const size_t at = sizeof kRar4; // HEAD_CRC(2) HEAD_TYPE(1) HEAD_FLAGS(2)
        return head.size() >= at + 5 && head[at + 2] == 0x73 && (head[at + 3] & 1);
    }
    if (format == ArchiveFormat::Unknown) return false;
    const std::string ext = platform::ToUtf8(file.extension());
    return ext.size() == 4 && std::all_of(ext.begin() + 1, ext.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
}

#if !defined(_WIN32)
// libarchive turns the names it reads (UTF-16 in 7z and RAR, UTF-8 in ZIP) into the thread's locale: on Linux that is
// "C" in a launcher that never sets one, which loses every non-ASCII letter. Each call runs in C.UTF-8 instead, for
// this thread only (glibc builds C.UTF-8 in since 2.35).
class Utf8Scope {
  public:
    Utf8Scope() {
        if (const locale_t utf8 = Utf8Locale()) old_ = uselocale(utf8), set_ = true;
    }
    ~Utf8Scope() {
        if (set_) uselocale(old_);
    }
    Utf8Scope(const Utf8Scope &) = delete;
    Utf8Scope &operator=(const Utf8Scope &) = delete;

  private:
    static locale_t Utf8Locale() {
        static const locale_t utf8 = [] {
            locale_t l = newlocale(LC_CTYPE_MASK, "C.UTF-8", locale_t{});
            if (!l) l = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", locale_t{});
            return l;
        }();
        return utf8;
    }
    locale_t old_{};
    bool set_ = false;
};
#else
struct Utf8Scope {};
#endif

bool ValidUtf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        size_t n = 0; // the continuation bytes after c
        if (c >= 0xC2 && c <= 0xDF) n = 1;
        else if (c >= 0xE0 && c <= 0xEF) n = 2;
        else if (c >= 0xF0 && c <= 0xF4) n = 3;
        else if (c >= 0x80) return false;
        if (i + n >= s.size() && n) return false;
        for (size_t k = 1; k <= n; ++k)
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        i += n + 1;
    }
    return true;
}

// A name libarchive holds in up to three forms: the wide one on Windows (as Windows would decode it), UTF-8, else
// the bytes as stored, decoded here.
std::string Utf8Of(archive_entry *e, const wchar_t *(*wide)(archive_entry *), const char *(*utf8)(archive_entry *),
                   const char *(*raw)(archive_entry *)) {
#if defined(_WIN32)
    if (const wchar_t *w = wide(e)) return platform::ToUtf8(fs::path(w));
#else
    (void)wide;
#endif
    if (const char *u = utf8(e); u && ValidUtf8(u)) return u;
    if (const char *r = raw(e)) return LegacyNameToUtf8(r);
    return {};
}

std::string Slashed(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

bool Mentions(const std::string &text, std::initializer_list<const char *> words) {
    std::string lower = text;
    for (char &c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return std::any_of(words.begin(), words.end(), [&](const char *w) { return lower.find(w) != std::string::npos; });
}

class LibarchiveReader final : public IArchiveReader {
  public:
    LibarchiveReader(archive *a, ArchiveFormat format) : a_(a), format_(format) {}
    ~LibarchiveReader() override { archive_read_free(a_); }
    LibarchiveReader(const LibarchiveReader &) = delete;
    LibarchiveReader &operator=(const LibarchiveReader &) = delete;

    ArchiveFormat Format() const override { return format_; }
    ArchiveFault Fault() const override { return fault_; }
    const std::string &Error() const override { return error_; }

    bool Next(ArchiveEntry &out) override {
        if (fault_ != ArchiveFault::None) return false;
        [[maybe_unused]] const Utf8Scope utf8;
        archive_entry *e = nullptr;
        const int r = archive_read_next_header(a_, &e);
        if (r == ARCHIVE_EOF) return false;
        if (r < ARCHIVE_WARN || !e) return Fail(ArchiveFault::Damaged);
        // ARCHIVE_WARN: a name not in the locale's charset, or a field skipped; the entry is still whole
        out = {};
        out.name = Slashed(Utf8Of(e, archive_entry_pathname_w, archive_entry_pathname_utf8, archive_entry_pathname));
        const auto type = archive_entry_filetype(e);
        out.folder = type == AE_IFDIR;
        if (out.folder && !out.name.empty() && out.name.back() != '/') out.name += '/';
        if (archive_entry_hardlink(e) || archive_entry_hardlink_w(e)) {
            out.hard_link = true;
            out.target = Slashed(Utf8Of(e, archive_entry_hardlink_w, archive_entry_hardlink_utf8, archive_entry_hardlink));
        } else if (type == AE_IFLNK) {
            out.link = true;
            out.target = Slashed(Utf8Of(e, archive_entry_symlink_w, archive_entry_symlink_utf8, archive_entry_symlink));
        }
        out.size = archive_entry_size_is_set(e) && archive_entry_size(e) > 0 ? static_cast<uint64_t>(archive_entry_size(e)) : 0;
        out.mode = static_cast<uint32_t>(archive_entry_perm(e)) & 0777u;
        out.encrypted = archive_entry_is_encrypted(e) != 0;
        encrypted_ = out.encrypted;
        return true;
    }

    bool Read(const Sink &sink) override {
        if (fault_ != ArchiveFault::None) return false;
        if (encrypted_) {
            fault_ = ArchiveFault::Encrypted;
            error_ = "the archive needs a password";
            return false;
        }
        [[maybe_unused]] const Utf8Scope utf8;
        buffer_.resize(1 << 18);
        for (;;) {
            const la_ssize_t n = archive_read_data(a_, buffer_.data(), buffer_.size());
            if (n == 0) return true;
            if (n < 0) return Fail(ArchiveFault::Damaged);
            if (!sink(buffer_.data(), static_cast<size_t>(n))) return false;
        }
    }

  private:
    // The error libarchive gives, sorted: a password or another volume needed, else a damaged archive.
    bool Fail(ArchiveFault otherwise) {
        const char *text = archive_error_string(a_);
        error_ = text ? text : "the archive could not be read";
        if (archive_read_has_encrypted_entries(a_) > 0 || Mentions(error_, {"encrypt", "passphrase", "password"}))
            fault_ = ArchiveFault::Encrypted;
        else if (Mentions(error_, {"volume"}))
            fault_ = ArchiveFault::MultiVolume;
        else
            fault_ = otherwise;
        return false;
    }

    archive *a_;
    ArchiveFormat format_;
    ArchiveFault fault_ = ArchiveFault::None;
    std::string error_;
    bool encrypted_ = false;
    std::vector<unsigned char> buffer_;
};

// CP437's upper half (0x80-0xFF) as Unicode code points.
constexpr std::array<char16_t, 128> kCp437 = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0};

} // namespace

ArchiveFormat SniffArchive(std::span<const unsigned char> head) {
    if (StartsWith(head, kZip) || StartsWith(head, kZipEmpty) || StartsWith(head, kZipSplit)) return ArchiveFormat::Zip;
    if (StartsWith(head, kRar4) || StartsWith(head, kRar5)) return ArchiveFormat::Rar;
    if (StartsWith(head, k7z)) return ArchiveFormat::SevenZip;
    return ArchiveFormat::Unknown;
}

ArchiveFormat SniffArchive(const fs::path &file) {
    const std::vector<unsigned char> head = Head(file, 16);
    return SniffArchive(head);
}

std::string_view FormatName(ArchiveFormat format) {
    switch (format) {
    case ArchiveFormat::Zip: return "zip";
    case ArchiveFormat::Rar: return "rar";
    case ArchiveFormat::SevenZip: return "7z";
    case ArchiveFormat::Unknown: break;
    }
    return "";
}

const std::vector<std::string> &ReadableArchiveFormats() {
    static const std::vector<std::string> formats = {"zip", "rar", "7z"};
    return formats;
}

std::string LegacyNameToUtf8(std::string_view bytes) {
    if (ValidUtf8(bytes)) return std::string(bytes);
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const char ch : bytes) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80) {
            out += ch;
            continue;
        }
        const char16_t u = kCp437[static_cast<size_t>(c) - 0x80];
        if (u < 0x800) {
            out += static_cast<char>(0xC0 | (u >> 6));
        } else {
            out += static_cast<char>(0xE0 | (u >> 12));
            out += static_cast<char>(0x80 | ((u >> 6) & 0x3F));
        }
        out += static_cast<char>(0x80 | (u & 0x3F));
    }
    return out;
}

std::unique_ptr<IArchiveReader> OpenArchive(const fs::path &file, ArchiveFault *fault, std::string *error) {
    auto fail = [&](ArchiveFault why, std::string text) -> std::unique_ptr<IArchiveReader> {
        if (fault) *fault = why;
        if (error) *error = std::move(text);
        return nullptr;
    };
    const std::vector<unsigned char> head = Head(file, 64);
    const ArchiveFormat format = SniffArchive(head);
    const std::string name = platform::ToUtf8(file.filename());
    if (format == ArchiveFormat::Unknown) return fail(ArchiveFault::NotArchive, "not an archive Infinity reads: " + name);
    if (OneOfVolumes(head, format, file)) return fail(ArchiveFault::MultiVolume, "one part of a split archive: " + name);

    [[maybe_unused]] const Utf8Scope utf8;
    archive *a = archive_read_new();
    if (!a) return fail(ArchiveFault::Damaged, "out of memory");
    switch (format) {
    case ArchiveFormat::Zip: archive_read_support_format_zip_seekable(a); break; // the central directory, as unzip reads it
    case ArchiveFormat::Rar:
        archive_read_support_format_rar(a);
        archive_read_support_format_rar5(a);
        break;
    case ArchiveFormat::SevenZip: archive_read_support_format_7zip(a); break;
    case ArchiveFormat::Unknown: break;
    }
#if defined(_WIN32)
    const int r = archive_read_open_filename_w(a, file.c_str(), 1 << 16);
#else
    const int r = archive_read_open_filename(a, file.c_str(), 1 << 16);
#endif
    if (r != ARCHIVE_OK) {
        const char *text = archive_error_string(a);
        std::string why = name + ": " + (text ? text : "cannot be read");
        // (archive_read_has_encrypted_entries is not asked: after a failed open, the format's state is gone)
        const bool locked = Mentions(why, {"encrypt", "passphrase", "password"});
        archive_read_free(a);
        return fail(locked ? ArchiveFault::Encrypted : ArchiveFault::Damaged, std::move(why));
    }
    return std::make_unique<LibarchiveReader>(a, format);
}

} // namespace infinity::core::system
