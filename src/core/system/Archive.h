#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// The archives mods and games come in, read inside the launcher (no unzip, unrar or 7z on the machine): ZIP, RAR 4
// and 5, and 7z, told apart by their first bytes, never by their name (GameBanana serves RARs named .zip).
namespace infinity::core::system {

enum class ArchiveFormat { Unknown, Zip, Rar, SevenZip };

// What the first bytes of a file are (a few dozen are enough). Unknown: none of the formats read.
ArchiveFormat SniffArchive(std::span<const unsigned char> head);
ArchiveFormat SniffArchive(const std::filesystem::path &file);
// "zip", "rar", "7z" ("" for Unknown).
std::string_view FormatName(ArchiveFormat format);
// The archives read, by extension: what a file picker offers.
const std::vector<std::string> &ReadableArchiveFormats();

// One entry of an archive, as it names itself: UTF-8 ('\' made '/', a legacy code page decoded), a folder's name
// ending in '/'.
struct ArchiveEntry {
    std::string name;
    uint64_t size = 0;      // unpacked
    bool folder = false;
    bool link = false;      // a symbolic link: target is where it points, from its folder
    bool hard_link = false; // a hard link: target is the entry it is, from the archive's top
    std::string target;
    uint32_t mode = 0;      // Unix permission bits (0777) when the archive keeps them, else 0
    bool encrypted = false; // its data needs a password
};

// Why an archive could not be read or unpacked.
enum class ArchiveFault {
    None,
    NotArchive,  // none of the formats read (or not there)
    Encrypted,   // a password is needed
    MultiVolume, // one part of an archive split across several files
    Damaged,     // truncated or corrupt
    Unsafe,      // an entry would land outside the folder
    Disk,        // a file could not be written
    Cancelled,
};

// One archive, read entry by entry from the start (a solid RAR or 7z is only read that way).
class IArchiveReader {
  public:
    virtual ~IArchiveReader() = default;
    virtual ArchiveFormat Format() const = 0;
    // The next entry; false at the end, or on an error (Fault() is then not None).
    virtual bool Next(ArchiveEntry &entry) = 0;
    // The current entry's bytes, in order. false on an error, or once sink returns false (it is not called again).
    using Sink = std::function<bool(const void *data, size_t size)>;
    virtual bool Read(const Sink &sink) = 0;
    virtual ArchiveFault Fault() const = 0;
    virtual const std::string &Error() const = 0; // for the log, in English
};

// The archive opened by what it holds; nullptr with fault and error set when it cannot be read.
std::unique_ptr<IArchiveReader> OpenArchive(const std::filesystem::path &archive, ArchiveFault *fault, std::string *error);

// What an archive holds, without unpacking it; nullopt with error (and fault) set when it cannot be read.
std::optional<std::vector<ArchiveEntry>> ListArchive(const std::filesystem::path &archive, std::string *error,
                                                     ArchiveFault *fault = nullptr);

struct ExtractResult {
    bool ok = false;
    ArchiveFault fault = ArchiveFault::None;
    std::string error;
    uint64_t files = 0, bytes = 0;
};

// Unpacks an archive into dest: the recomps' Windows packages, the mods, a game's files.
// strip: a leading folder whose contents go to dest ("mkw-recomp/"); entries outside it are skipped. "*/": the one
// folder every entry is in, when there is one.
// Safe on any system: refuses an entry that would land outside dest (absolute, a drive, "..") and a link that points
// outside it (links are made last, and checked once made); a name that differs only by letter case from one already
// in dest (or unpacked before) is that one (CaseFoldedTree). Keeps the executable bit of archives that carry Unix
// modes. Each file is written as name.part, then renamed. on_progress: bytes written so far. keeps: whether a file
// that is there already stays as it is (the player's own).
ExtractResult ExtractArchive(const std::filesystem::path &archive, const std::filesystem::path &dest, const std::string &strip,
                             const std::function<void(uint64_t bytes)> &on_progress, const std::atomic<bool> &cancel,
                             const std::function<bool(const std::filesystem::path &file)> &keeps = {});

// An entry's name made a path under a folder, strip taken off its front: empty when it must not be written (absolute,
// a drive, "..", an NTFS stream, a name Windows bends (a trailing dot or space), or outside strip). '\' is a separator.
std::filesystem::path SafeRelative(std::string name, const std::string &strip);

// A link named entry (from the archive's top) pointing at target stays under the archive's top: target relative,
// no drive, never above the top once its ".." are walked.
bool LinkStaysInside(std::string_view entry, std::string_view target);

// "name/" when every entry is under that one folder, else "".
std::string CommonTopFolder(const std::vector<ArchiveEntry> &entries);

// Bytes in a legacy code page made UTF-8: valid UTF-8 is kept, anything else read as CP437 (what ZIPs made on Windows
// without the UTF-8 flag use; RAR 4's non-Unicode names too).
std::string LegacyNameToUtf8(std::string_view bytes);

// Where an archive's paths land under root, letter case folded as Windows does it: each name that differs only by
// letter case (ASCII) from one already there, or from one this tree handed out before, is that one. A mod made on
// Windows says "Romfs/Data.bin" where the game's tree on Linux has "romfs/data.bin"; both then land in one place.
class CaseFoldedTree {
  public:
    explicit CaseFoldedTree(std::filesystem::path root) : root_(std::move(root)) {}
    // root / relative, each name folded onto the one there. relative holds no "." or "..".
    std::filesystem::path Resolve(const std::filesystem::path &relative);

  private:
    using Names = std::unordered_map<std::string, std::filesystem::path>; // lower-case name: the name used
    Names &Listing(const std::filesystem::path &dir);
    std::filesystem::path root_;
    std::unordered_map<std::string, Names> dirs_; // by the folder's path
};

} // namespace infinity::core::system
