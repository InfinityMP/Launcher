#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/config/DataLocation.h"
#include "core/config/IniFile.h"
#include "core/games/Library.h"
#include "core/platform/Paths.h"
#include "core/update/UpdatePackage.h"

namespace fs = std::filesystem;
using namespace infinity::core::config;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Write(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string Read(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// INFINITY_DATA_DIR is the tests' own (it would come before infinity.ini): out of the way while one runs
struct NoDataEnv {
    std::string saved;
    NoDataEnv() {
        if (const char *v = std::getenv("INFINITY_DATA_DIR")) saved = v;
#ifdef _WIN32
        _putenv_s("INFINITY_DATA_DIR", "");
#else
        unsetenv("INFINITY_DATA_DIR");
#endif
    }
    ~NoDataEnv() {
#ifdef _WIN32
        _putenv_s("INFINITY_DATA_DIR", saved.c_str());
#else
        if (!saved.empty()) setenv("INFINITY_DATA_DIR", saved.c_str(), 1);
#endif
    }
};

} // namespace

TEST_CASE("data folder: --data-folder, then infinity.ini (portable, a folder of its own), else the user's") {
    const NoDataEnv env;
    const fs::path app = Fresh("data-resolve");
    CHECK(ResolveDataFolder({}, app).place == DataPlace::User);
    CHECK(ResolveDataFolder({}, app).folder == infinity::core::platform::UserLauncherDataDir());
    Write(app / DataIni(), "; the launcher's data\n[data]\nlocation = portable\n");
    const DataFolder portable = ResolveDataFolder({}, app);
    CHECK(portable.place == DataPlace::Portable);
    CHECK(portable.folder == (app / "data").lexically_normal());
    CHECK(portable.from == "infinity.ini");
    CHECK_FALSE(portable.fixed);
    Write(app / DataIni(), "[data]\nlocation = user\nfolder = elsewhere\n");
    CHECK(ResolveDataFolder({}, app).folder == (app / "elsewhere").lexically_normal());
    const DataFolder flag = ResolveDataFolder(app / "flag", app);
    CHECK(flag.fixed);
    CHECK(flag.folder == (app / "flag").lexically_normal());
}

TEST_CASE("data folder: a move asked in Settings happens at the next start; what the new place has stays") {
    const NoDataEnv env;
    const fs::path app = Fresh("data-move"), old = app / "old-home";
    Write(old / "settings.json", "{\"language\":\"pt-BR\"}");
    Write(old / "logs" / "launcher.log", "log");
    Write(old / "cache" / "avatars" / "a.png", "png");
    Write(app / DataIni(), "; kept\n[data]\nlocation = user\n");
    std::string error;
    REQUIRE(RequestDataMove(app, DataPlace::Portable, old, &error));
    CHECK(Read(app / DataIni()).find("; kept") != std::string::npos);
    Write(app / "data" / "logs" / "launcher.log", "already here");
    REQUIRE(FinishDataMove(app, {}, &error));
    CHECK(Read(app / "data" / "settings.json") == "{\"language\":\"pt-BR\"}");
    CHECK(Read(app / "data" / "cache" / "avatars" / "a.png") == "png");
    CHECK(Read(app / "data" / "logs" / "launcher.log") == "already here");
    CHECK_FALSE(fs::exists(old));
    CHECK_FALSE(IniFile::Load(app / DataIni())->Get("move_from"));
    CHECK(ResolveDataFolder({}, app).place == DataPlace::Portable);
    CHECK(FinishDataMove(app, {}, &error)); // nothing asked: nothing done
}

TEST_CASE("a whole folder moves: a rename on the same disk, never onto files, never into itself") {
    const fs::path dir = Fresh("move-whole");
    Write(dir / "lib" / "mkw" / "mkw.exe", "exe");
    Write(dir / "lib" / "mkw" / "recompdata" / "user" / "save.bin", "save");
    std::string error;
    uint64_t done = 0, total = 0;
    REQUIRE(MoveWhole(dir / "lib" / "mkw", dir / "other" / "mkw", [&](const DataMoveProgress &p) { done = p.done, total = p.total; }, &error));
    CHECK(Read(dir / "other" / "mkw" / "recompdata" / "user" / "save.bin") == "save");
    CHECK_FALSE(fs::exists(dir / "lib" / "mkw"));
    CHECK(total == 7);
    CHECK(done == total);
    Write(dir / "lib" / "sf" / "a", "a");
    Write(dir / "taken" / "sf" / "b", "b");
    CHECK_FALSE(MoveWhole(dir / "lib" / "sf", dir / "taken" / "sf", {}, &error));
    CHECK(Read(dir / "lib" / "sf" / "a") == "a");
    CHECK_FALSE(MoveWhole(dir / "lib", dir / "lib" / "sf" / "x", {}, &error));
}

TEST_CASE("library.json keeps the library's folder beside its games") {
    const fs::path dir = Fresh("library-folder");
    infinity::core::games::JsonLibraryStore store(dir / "library.json");
    infinity::core::games::LibraryEntry e;
    e.game_id = "mkw";
    e.install = dir / "games" / "mkw";
    REQUIRE(store.Save({e}));
    CHECK(store.Folder().empty());
    REQUIRE(store.SaveFolder(dir / "games"));
    infinity::core::games::JsonLibraryStore again(dir / "library.json");
    CHECK(again.Folder() == dir / "games");
    REQUIRE(again.Load().size() == 1);
    CHECK(again.Folder() == dir / "games");
}

TEST_CASE("an update never replaces the player's infinity.ini") {
    CHECK(infinity::core::update::IsPlayerFile("infinity.ini"));
    CHECK(infinity::core::update::IsPlayerFile("Infinity.INI"));
    CHECK_FALSE(infinity::core::update::IsPlayerFile("infinity-launcher.exe"));
}
TEST_CASE("infinity.ini: made at the start when there is none, and a player's own is never reset") {
    const NoDataEnv env;
    const fs::path app = Fresh("data-ini-ensure");
    // none: a new one, the user's folder, its choices in comments
    REQUIRE(EnsureDataIni(app));
    const std::string made = Read(app / DataIni());
    CHECK(made.find("location = portable") != std::string::npos); // the comment naming the choice
    CHECK(IniFile::Load(app / DataIni())->Get("location") == "user");
    CHECK(ResolveDataFolder({}, app).place == DataPlace::User);
    // the player's own: every line stays, whatever a newer launcher brings
    const std::string own = "[data]\r\nlocation = portable ; mine\r\n";
    Write(app / DataIni(), own);
    REQUIRE(EnsureDataIni(app));
    CHECK(Read(app / DataIni()) == own);
    Write(app / DataIni(), "[data]\nfolder = D:/Games/Infinity\n");
    REQUIRE(EnsureDataIni(app));
    CHECK_FALSE(IniFile::Load(app / DataIni())->Get("location"));
    // emptied: what it lacks is added back at the default
    Write(app / DataIni(), "");
    REQUIRE(EnsureDataIni(app));
    CHECK(IniFile::Load(app / DataIni())->Get("location") == "user");
}

TEST_CASE("infinity.ini: lost beside a portable launcher, made again saying portable (the data stays found)") {
    const NoDataEnv env;
    const fs::path app = Fresh("data-ini-portable");
    Write(app / "data" / "library.json", "{\"format\":1,\"games\":[]}");
    REQUIRE(EnsureDataIni(app));
    CHECK(ResolveDataFolder({}, app).place == DataPlace::Portable);
}