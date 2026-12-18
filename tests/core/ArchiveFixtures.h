#pragma once

// The small archives of tests/fixtures/archives, built into the tests (tools/fixtures/make_archives.py made them):
// "Cool Mod/" with Romfs/data.bin ("romfs data " 20 times), readme.txt ("hello") and "Ünïcödé ñame.txt" ("unicode")
// as RAR 5 (solid), 7z (LZMA2, PPMd); RAR 4 from libarchive's tests (test.txt, a link to it, testdir/test.txt); ZIPs
// with Unix modes, a link, CP437 and backslashed names; archives that must not unpack (a link or names that leave,
// passwords, one volume of several).

#include <filesystem>
#include <fstream>
#include <span>
#include <string_view>

namespace fixtures {

inline constexpr unsigned char kModRar[] = {
#embed "../fixtures/archives/mod.rar"
};
inline constexpr unsigned char kMod7z[] = {
#embed "../fixtures/archives/mod.7z"
};
inline constexpr unsigned char kModPpmd7z[] = {
#embed "../fixtures/archives/mod-ppmd.7z"
};
inline constexpr unsigned char kRar4[] = {
#embed "../fixtures/archives/rar4.rar"
};
inline constexpr unsigned char kUnixZip[] = {
#embed "../fixtures/archives/unix.zip"
};
inline constexpr unsigned char kLinkOutZip[] = {
#embed "../fixtures/archives/link-out.zip"
};
inline constexpr unsigned char kTraversalZip[] = {
#embed "../fixtures/archives/traversal.zip"
};
inline constexpr unsigned char kAbsoluteZip[] = {
#embed "../fixtures/archives/absolute.zip"
};
inline constexpr unsigned char kDriveZip[] = {
#embed "../fixtures/archives/drive.zip"
};
inline constexpr unsigned char kLockedZip[] = {
#embed "../fixtures/archives/locked.zip"
};
inline constexpr unsigned char kLockedRar[] = {
#embed "../fixtures/archives/locked.rar"
};
inline constexpr unsigned char kLockedHeadersRar[] = {
#embed "../fixtures/archives/locked-headers.rar"
};
inline constexpr unsigned char kRar4Locked[] = {
#embed "../fixtures/archives/rar4-locked.rar"
};
inline constexpr unsigned char kRar4LockedHeaders[] = {
#embed "../fixtures/archives/rar4-locked-headers.rar"
};
inline constexpr unsigned char kSplitRar[] = {
#embed "../fixtures/archives/split.part1.rar"
};

// The bytes written as a file (its folder made).
inline std::filesystem::path Put(std::span<const unsigned char> bytes, const std::filesystem::path &file) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return file;
}

} // namespace fixtures
