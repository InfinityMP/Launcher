#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/system/Archive.h"

// What a mod archive holds, read from its list of entries: no file is written. Pure.
namespace infinity::core::mods {

// The most an archive may unpack to: the largest mods are a few hundred MB; more is a zip bomb, or not a mod.
inline constexpr uint64_t kMaxModBytes = 8ull << 30;
inline constexpr size_t kMaxModFiles = 50'000;

struct ArchiveLook {
    // The folders that are a mod: a marker at their top ("romfs/", "plugin/", "mod.json"), shallowest first. "" is the
    // archive's top; else "Folder/" or "Folder/Option A/". One per mod: an archive of options holds several.
    std::vector<std::string> roots;
    std::string unsafe;     // an entry that would land outside the archive, or a link pointing outside it ("" none)
    std::string locked;     // an entry that needs a password ("" none)
    uint64_t bytes = 0;     // unpacked, every entry
    size_t files = 0;
    bool TooBig() const { return bytes > kMaxModBytes || files > kMaxModFiles; }
};

// markers: names compared without letter case ("romfs" is a folder or a file of that name).
ArchiveLook LookAtArchive(const std::vector<system::ArchiveEntry> &entries, const std::vector<std::string> &markers);

// An entry's name can be unpacked under a folder: relative, no "..", no drive, no name Windows bends (a trailing dot or
// space), no NTFS stream.
bool SafeEntryName(std::string_view name);

// A name fit for a mod's folder (and for the comma-separated list a recomp reads): letters, digits, spaces, "_" and
// "-", other characters made "_", at most 63 bytes, no space or "_" at either end. "" when nothing is left.
std::string CleanFolderName(std::string_view wanted);

// What a root is called for the player and for its folder: its last folder ("Option A"), or the archive's name for the
// archive's top.
std::string RootName(const std::string &root, const std::filesystem::path &archive);

// A file of a mod's folder (its path in it) is one an update keeps, as the recomps read a mod.json's "keep"
// ("settings.ini", "*.log"): a pattern with a '/' matches the path, else the file's name; '*' and '?', letter case aside.
bool KeptByMod(const std::vector<std::string> &patterns, std::string path);

} // namespace infinity::core::mods
