#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

#include <miniz.h>

#include "core/platform/Paths.h"
#include "core/system/Archive.h"
#include "ArchiveFixtures.h"

namespace fs = std::filesystem;
using namespace infinity::core::system;
using infinity::core::platform::FromUtf8;
using infinity::core::platform::ToUtf8;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / "archive" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::set<std::string> Names(const std::vector<ArchiveEntry> &entries) {
    std::set<std::string> names;
    for (const ArchiveEntry &e : entries) names.insert(e.name);
    return names;
}

std::set<std::string> Children(const fs::path &dir) {
    std::set<std::string> names;
    for (const auto &e : fs::directory_iterator(dir)) names.insert(ToUtf8(e.path().filename()));
    return names;
}

const std::atomic<bool> kGoOn{false};

ExtractResult Unpack(const fs::path &archive, const fs::path &dest, const std::string &strip = "") {
    return ExtractArchive(archive, dest, strip, {}, kGoOn);
}

const std::string kUnicode = "\xC3\x9Cn\xC3\xAF" "c\xC3\xB6" "d\xC3\xA9 \xC3\xB1" "ame.txt"; // "Ünïcödé ñame.txt"

} // namespace

TEST_CASE("an archive is told by its first bytes, not its name") {
    const fs::path dir = Fresh("sniff");
    CHECK(SniffArchive(fixtures::Put(fixtures::kModRar, dir / "a.zip")) == ArchiveFormat::Rar); // GameBanana does this
    CHECK(SniffArchive(fixtures::Put(fixtures::kRar4, dir / "b.rar")) == ArchiveFormat::Rar);
    CHECK(SniffArchive(fixtures::Put(fixtures::kMod7z, dir / "c.rar")) == ArchiveFormat::SevenZip);
    CHECK(SniffArchive(fixtures::Put(fixtures::kUnixZip, dir / "d.7z")) == ArchiveFormat::Zip);
    std::ofstream(dir / "e.zip") << "just text";
    CHECK(SniffArchive(dir / "e.zip") == ArchiveFormat::Unknown);
    CHECK(SniffArchive(dir / "missing.zip") == ArchiveFormat::Unknown);
    CHECK(FormatName(ArchiveFormat::SevenZip) == "7z");
    CHECK(ReadableArchiveFormats() == std::vector<std::string>{"zip", "rar", "7z"});

    ArchiveFault fault = ArchiveFault::None;
    std::string error;
    CHECK_FALSE(ListArchive(dir / "e.zip", &error, &fault));
    CHECK(fault == ArchiveFault::NotArchive);
}

TEST_CASE("RAR 5, 7z (LZMA2 and PPMd) and a RAR named .zip unpack alike") {
    const fs::path dir = Fresh("formats");
    const fs::path rar = fixtures::Put(fixtures::kModRar, dir / "mod.rar");
    const fs::path sevenz = fixtures::Put(fixtures::kMod7z, dir / "mod.7z");
    const fs::path ppmd = fixtures::Put(fixtures::kModPpmd7z, dir / "ppmd.7z");
    const fs::path renamed = fixtures::Put(fixtures::kModRar, dir / "really-a-rar.zip");
    for (const fs::path &archive : {rar, sevenz, ppmd, renamed}) {
        CAPTURE(ToUtf8(archive.filename()));
        std::string error;
        const auto entries = ListArchive(archive, &error);
        REQUIRE_MESSAGE(entries, error);
        const std::set<std::string> want = {"Cool Mod/", "Cool Mod/Romfs/", "Cool Mod/Romfs/data.bin", "Cool Mod/readme.txt",
                                            "Cool Mod/" + kUnicode};
        CHECK(Names(*entries) == want);
        CHECK(CommonTopFolder(*entries) == "Cool Mod/");
        const auto data = std::find_if(entries->begin(), entries->end(), [](const ArchiveEntry &e) { return e.name == "Cool Mod/Romfs/data.bin"; });
        REQUIRE(data != entries->end());
        CHECK(data->size == 220);
        CHECK_FALSE(data->folder);

        const fs::path out = dir / ("out-" + ToUtf8(archive.stem()));
        uint64_t seen = 0;
        const ExtractResult r = ExtractArchive(archive, out, "*/", [&](uint64_t bytes) { seen = bytes; }, kGoOn);
        REQUIRE_MESSAGE(r.ok, r.error);
        CHECK(r.files == 3);
        CHECK(seen == 220 + 5 + 7);
        CHECK(Read(out / "Romfs" / "data.bin") == [] {
            std::string s;
            for (int i = 0; i < 20; ++i) s += "romfs data ";
            return s;
        }());
        CHECK(Read(out / "readme.txt") == "hello");
        CHECK(Read(out / FromUtf8(kUnicode)) == "unicode");
    }
}

TEST_CASE("RAR 4: files, a folder and a link inside") {
    const fs::path dir = Fresh("rar4");
    const fs::path rar = fixtures::Put(fixtures::kRar4, dir / "old.rar");
    std::string error;
    const auto entries = ListArchive(rar, &error);
    REQUIRE_MESSAGE(entries, error);
    CHECK(Names(*entries) == std::set<std::string>{"test.txt", "testlink", "testdir/test.txt", "testdir/", "testemptydir/"});
    const auto link = std::find_if(entries->begin(), entries->end(), [](const ArchiveEntry &e) { return e.name == "testlink"; });
    REQUIRE(link != entries->end());
    CHECK(link->link);
    CHECK(link->target == "test.txt");
    const ExtractResult r = Unpack(rar, dir / "out");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(Read(dir / "out" / "test.txt") == "test text document\r\n");
    CHECK(Read(dir / "out" / "testdir" / "test.txt") == "test text document\r\n");
    CHECK(fs::is_directory(dir / "out" / "testemptydir"));
    CHECK(Read(dir / "out" / "testlink") == "test text document\r\n"); // a link, or a copy where links cannot be made
#if !defined(_WIN32)
    CHECK(fs::is_symlink(dir / "out" / "testlink"));
#endif
}

TEST_CASE("a ZIP from Unix and Windows: modes, a link, legacy and backslashed names") {
    const fs::path dir = Fresh("unix-zip");
    const fs::path zip = fixtures::Put(fixtures::kUnixZip, dir / "tool.zip");
    std::string error;
    const auto entries = ListArchive(zip, &error);
    REQUIRE_MESSAGE(entries, error);
    const std::set<std::string> names = Names(*entries);
    CHECK(names.contains("Tool/\xC3\xB1" "and\xC3\xBA.txt")); // "ñandú", flagged UTF-8
    CHECK(names.contains("Tool/Sub/back.txt"));
    // "caf\x82.txt" without the UTF-8 flag: CP437 (Windows reads it in its OEM code page, CP437 or CP850 in the West)
    const auto legacy = std::find_if(names.begin(), names.end(), [](const std::string &n) { return n.starts_with("Tool/caf"); });
    REQUIRE(legacy != names.end());
#if !defined(_WIN32)
    CHECK(*legacy == "Tool/caf\xC3\xA9.txt");
#endif
    for (const ArchiveEntry &e : *entries) {
        if (e.name == "Tool/run.sh") CHECK((e.mode & 0111) != 0);
        if (e.name == "Tool/data.txt") CHECK((e.mode & 0111) == 0);
        if (e.name == "Tool/latest") CHECK((e.link && e.target == "run.sh"));
    }

    const ExtractResult r = Unpack(zip, dir / "out", "*/");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(Read(dir / "out" / "run.sh") == "#!/bin/sh\necho hi\n");
    CHECK(Read(dir / "out" / "Sub" / "back.txt") == "back");
    CHECK(Read(dir / "out" / FromUtf8("\xC3\xB1" "and\xC3\xBA.txt")) == "utf8");
    CHECK(Read(dir / "out" / FromUtf8(legacy->substr(5))) == "cp437");
    CHECK(Read(dir / "out" / "latest") == "#!/bin/sh\necho hi\n");
#if !defined(_WIN32)
    const fs::perms run = fs::status(dir / "out" / "run.sh").permissions();
    CHECK((run & fs::perms::owner_exec) != fs::perms::none);
    CHECK((fs::status(dir / "out" / "data.txt").permissions() & fs::perms::owner_exec) == fs::perms::none);
    CHECK(fs::is_symlink(dir / "out" / "latest"));
#endif
}

TEST_CASE("nothing is written outside: '..', absolute, a drive, a link that leaves") {
    const fs::path dir = Fresh("unsafe");
    for (const auto &[bytes, name] : {std::pair{std::span<const unsigned char>(fixtures::kTraversalZip), "traversal.zip"},
                                      std::pair{std::span<const unsigned char>(fixtures::kAbsoluteZip), "absolute.zip"},
                                      std::pair{std::span<const unsigned char>(fixtures::kDriveZip), "drive.zip"},
                                      std::pair{std::span<const unsigned char>(fixtures::kLinkOutZip), "link-out.zip"}}) {
        CAPTURE(name);
        const fs::path out = dir / "deep" / "out";
        fs::remove_all(dir / "deep");
        const ExtractResult r = Unpack(fixtures::Put(bytes, dir / name), out);
        CHECK_FALSE(r.ok);
        CHECK(r.fault == ArchiveFault::Unsafe);
        CHECK_FALSE(fs::exists(dir / "deep" / "evil.txt"));
        CHECK_FALSE(fs::exists(dir / "evil.txt"));
        CHECK_FALSE(fs::exists(out / "Mod" / "romfs" / "out"));
    }
    CHECK(SafeRelative("a/../../b", "").empty());
    CHECK(SafeRelative("/etc/passwd", "").empty());
    CHECK(SafeRelative("C:\\Windows\\x", "").empty());
    CHECK(SafeRelative("a\\..\\..\\b", "").empty());
    CHECK(SafeRelative("file.txt:stream", "").empty());
    CHECK(SafeRelative("trailing./x", "").empty());
    CHECK(SafeRelative("a\\b/./c", "") == fs::path("a") / "b" / "c");
    CHECK(SafeRelative("top/a/b", "top/") == fs::path("a") / "b");
    CHECK(SafeRelative("other/a", "top/").empty());

    CHECK(LinkStaysInside("a/link", "b"));
    CHECK(LinkStaysInside("a/b/link", "../c"));
    CHECK(LinkStaysInside("a/link", ".."));
    CHECK_FALSE(LinkStaysInside("link", ".."));
    CHECK_FALSE(LinkStaysInside("a/link", "../../x"));
    CHECK_FALSE(LinkStaysInside("a/link", "/etc/passwd"));
    CHECK_FALSE(LinkStaysInside("a/link", "C:/x"));
    CHECK_FALSE(LinkStaysInside("a/link", "..\\..\\x"));
    CHECK_FALSE(LinkStaysInside("a/link", ""));
}

TEST_CASE("a password, one volume of several, a damaged archive: each said as such") {
    const fs::path dir = Fresh("faults");
    auto fault_of = [&](std::span<const unsigned char> bytes, const char *name) {
        const fs::path file = fixtures::Put(bytes, dir / name);
        ArchiveFault listed = ArchiveFault::None;
        std::string error;
        if (!ListArchive(file, &error, &listed)) return listed;
        const ExtractResult r = Unpack(file, dir / ("out-" + std::string(name)));
        CHECK_FALSE(r.ok);
        return r.fault;
    };
    CHECK(fault_of(fixtures::kLockedZip, "locked.zip") == ArchiveFault::Encrypted);
    CHECK(fault_of(fixtures::kLockedRar, "locked.rar") == ArchiveFault::Encrypted);
    CHECK(fault_of(fixtures::kLockedHeadersRar, "locked-headers.rar") == ArchiveFault::Encrypted);
    CHECK(fault_of(fixtures::kRar4Locked, "rar4-locked.rar") == ArchiveFault::Encrypted);
    CHECK(fault_of(fixtures::kRar4LockedHeaders, "rar4-locked-headers.rar") == ArchiveFault::Encrypted);
    CHECK(fault_of(fixtures::kSplitRar, "split.part1.rar") == ArchiveFault::MultiVolume);
    CHECK(fault_of(fixtures::kMod7z, "mod.7z.001") == ArchiveFault::MultiVolume);
    CHECK(fault_of(std::span(fixtures::kMod7z).first(sizeof fixtures::kMod7z / 2), "half.7z") == ArchiveFault::Damaged);
    std::string flipped(reinterpret_cast<const char *>(fixtures::kModRar), sizeof fixtures::kModRar);
    for (size_t i = flipped.size() / 2; i < flipped.size() / 2 + 8; ++i) flipped[i] = static_cast<char>(flipped[i] ^ 0x5A);
    CHECK(fault_of(std::span(reinterpret_cast<const unsigned char *>(flipped.data()), flipped.size()), "flipped.rar") == ArchiveFault::Damaged);

    // a ZIP whose compressed data is corrupt: its CRC tells
    mz_zip_archive a{};
    const fs::path zip = dir / "corrupt.zip";
    REQUIRE(mz_zip_writer_init_file(&a, zip.string().c_str(), 0));
    const std::string text(4000, 'x');
    REQUIRE(mz_zip_writer_add_mem(&a, "a.txt", text.data(), text.size(), MZ_BEST_COMPRESSION));
    REQUIRE(mz_zip_writer_finalize_archive(&a));
    mz_zip_writer_end(&a);
    std::string bytes = Read(zip);
    for (size_t i = 40; i < 50; ++i) bytes[i] = static_cast<char>(bytes[i] ^ 0x5A);
    std::ofstream(zip, std::ios::binary | std::ios::trunc) << bytes;
    const ExtractResult r = Unpack(zip, dir / "corrupt");
    CHECK_FALSE(r.ok);
    CHECK(r.fault == ArchiveFault::Damaged);
    CHECK_FALSE(fs::exists(dir / "corrupt" / "a.txt"));
    CHECK_FALSE(fs::exists(dir / "corrupt" / "a.txt.part"));
}

TEST_CASE("an archive cut anywhere is read to an end: whole entries, or a fault, never a hang") {
    const fs::path dir = Fresh("cut");
    for (const std::span<const unsigned char> whole : {std::span<const unsigned char>(fixtures::kModRar), std::span<const unsigned char>(fixtures::kRar4),
                                                       std::span<const unsigned char>(fixtures::kMod7z), std::span<const unsigned char>(fixtures::kUnixZip)}) {
        for (size_t n = 0; n < whole.size(); n += 3) {
            CAPTURE(n);
            const fs::path file = fixtures::Put(whole.first(n), dir / "cut.bin");
            const ExtractResult r = Unpack(file, dir / "out");
            if (!r.ok) CHECK(r.fault != ArchiveFault::None);
            fs::remove_all(dir / "out");
        }
    }
}

TEST_CASE("cancelled: stops before the next entry") {
    const fs::path dir = Fresh("cancel");
    const std::atomic<bool> cancel{true};
    const ExtractResult r = ExtractArchive(fixtures::Put(fixtures::kModRar, dir / "mod.rar"), dir / "out", "", {}, cancel);
    CHECK_FALSE(r.ok);
    CHECK(r.fault == ArchiveFault::Cancelled);
}

TEST_CASE("letter case: a name differing only by case lands on the one there") {
    const fs::path dir = Fresh("case");
    fs::create_directories(dir / "romfs" / "Sub");
    std::ofstream(dir / "romfs" / "data.bin") << "old";
    CaseFoldedTree tree(dir);
    CHECK(tree.Resolve(fs::path("Romfs") / "SUB" / "x.bin") == dir / "romfs" / "Sub" / "x.bin");
    CHECK(tree.Resolve(fs::path("ROMFS") / "Data.BIN") == dir / "romfs" / "data.bin");
    // names this tree handed out count too: an archive saying "New/" then "NEW/" fills one folder
    CHECK(tree.Resolve(fs::path("New") / "a") == dir / "New" / "a");
    CHECK(tree.Resolve(fs::path("NEW") / "b") == dir / "New" / "b");
    CHECK(tree.Resolve("other") == dir / "other");

    // unpacked into a tree that has romfs/: the archive's "Romfs/" is it (one folder on Linux too)
    const fs::path game = dir / "game";
    fs::create_directories(game / "romfs");
    std::ofstream(game / "romfs" / "data.bin") << "old";
    const ExtractResult r = Unpack(fixtures::Put(fixtures::kModRar, dir / "mod.rar"), game, "*/");
    REQUIRE_MESSAGE(r.ok, r.error);
    CHECK(Children(game).contains("romfs"));
    CHECK_FALSE(Children(game).contains("Romfs"));
    CHECK(Read(game / "romfs" / "data.bin").starts_with("romfs data"));
}

TEST_CASE("legacy names: CP437 decoded, UTF-8 kept") {
    CHECK(LegacyNameToUtf8("caf\x82") == "caf\xC3\xA9");
    CHECK(LegacyNameToUtf8("\xE4") == "\xCE\xA3"); // Sigma
    CHECK(LegacyNameToUtf8("\xC3\xB1") == "\xC3\xB1");
    CHECK(LegacyNameToUtf8("plain") == "plain");
    CHECK(LegacyNameToUtf8("\xC3") == "\xE2\x94\x9C"); // a lone lead byte is not UTF-8: CP437's box corner
}
