#include <doctest/doctest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "core/platform/Paths.h"
#include "core/system/FileTree.h"

namespace fs = std::filesystem;
using namespace infinity::core::system;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / "tree" / name;
    TreeFailures failed;
    RemoveTree(dir, {}, failed);
    fs::create_directories(dir);
    return dir;
}

void Put(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// A link to a folder as a player makes one: a junction on Windows (no rights needed), a symbolic link elsewhere.
bool LinkFolder(const fs::path &link, const fs::path &target) {
#if defined(_WIN32)
    const std::wstring line = L"mklink /J \"" + link.wstring() + L"\" \"" + target.wstring() + L"\" >nul";
    return _wsystem(line.c_str()) == 0;
#else
    std::error_code ec;
    fs::create_directory_symlink(target, link, ec);
    return !ec;
#endif
}

} // namespace

TEST_CASE("tree: removing a folder never empties what a link in it leads to") {
    const fs::path dir = Fresh("links");
    Put(dir / "elsewhere" / "profile" / "save.dat", "save");
    Put(dir / "install" / "game.exe", "exe");
    REQUIRE(LinkFolder(dir / "install" / "data", dir / "elsewhere"));
    CHECK(IsLink(dir / "install" / "data"));
    CHECK_FALSE(IsLink(dir / "install"));

    SUBCASE("nothing kept: the link goes, its folder stays") {
        TreeFailures failed;
        RemoveTree(dir / "install", {}, failed);
        CHECK(failed.empty());
        CHECK_FALSE(fs::exists(dir / "install"));
    }
    SUBCASE("a save reached through it is kept: the link stays too") {
        TreeFailures failed;
        RemoveTree(dir / "install", {dir / "install" / "data" / "profile"}, failed);
        CHECK(failed.empty());
        CHECK_FALSE(fs::exists(dir / "install" / "game.exe"));
        CHECK(Read(dir / "install" / "data" / "profile" / "save.dat") == "save");
    }
    CHECK(Read(dir / "elsewhere" / "profile" / "save.dat") == "save");
}

TEST_CASE("tree: read-only files go, kept ones and their folders stay") {
    const fs::path dir = Fresh("read-only");
    Put(dir / "a" / "locked.bin", "x");
    Put(dir / "b" / "keep" / "save.dat", "save");
    Put(dir / "b" / "other.bin", "x");
    fs::permissions(dir / "a" / "locked.bin", fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write, fs::perm_options::remove);
    TreeFailures failed;
    RemoveTree(dir, {dir / "b" / "keep"}, failed);
    CHECK(failed.empty());
    CHECK_FALSE(fs::exists(dir / "a"));
    CHECK_FALSE(fs::exists(dir / "b" / "other.bin"));
    CHECK(Read(dir / "b" / "keep" / "save.dat") == "save");
}

TEST_CASE("tree: a package over an install changes its own files and leaves the player's") {
    const fs::path dir = Fresh("merge");
    const fs::path to = dir / "install", from = dir / "package";
    Put(to / "game", "old");
    Put(to / "lib" / "a.so", "old");
    Put(to / "mods" / "mine" / "mod.json", "mine");
    Put(to / "userdata" / "settings.toml", "mine");
    Put(to / "recompdata" / "profile" / "save.dat", "mine");
    Put(to / "tools", "a file, now a folder");
    Put(from / "game", "new");
    Put(from / "lib" / "a.so", "new");
    Put(from / "lib" / "b.so", "new");
    Put(from / "mods" / "readme.txt", "new");
    Put(from / "userdata" / "settings.toml", "the package's");
    Put(from / "userdata" / "defaults.toml", "new");
    Put(from / "tools" / "t.py", "new");

    std::string error;
    REQUIRE_MESSAGE(MergeTree(from, to, {to / "userdata", to / "recompdata" / "profile"}, &error), error);
    CHECK(Read(to / "game") == "new");
    CHECK(Read(to / "lib" / "a.so") == "new");
    CHECK(Read(to / "lib" / "b.so") == "new");
    CHECK(Read(to / "tools" / "t.py") == "new");
    CHECK(Read(to / "mods" / "mine" / "mod.json") == "mine");
    CHECK(Read(to / "mods" / "readme.txt") == "new");
    CHECK(Read(to / "userdata" / "settings.toml") == "mine");
    CHECK(Read(to / "userdata" / "defaults.toml") == "new");
    CHECK(Read(to / "recompdata" / "profile" / "save.dat") == "mine");
}
