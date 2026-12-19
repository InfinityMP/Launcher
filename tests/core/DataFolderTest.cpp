// Where a game's {data} is, for each way an install can have come to be, and that the recomp is started on that folder.
#include <doctest/doctest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/GameService.h"
#include "core/games/PlayerFiles.h"
#include "core/platform/Paths.h"
#include "core/system/FileTree.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;
using infinity::core::system::SamePath;

namespace {

void Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

// An install of Mario Kart World with its program; its data where a test puts it.
struct Mkw {
    BuiltInCatalog catalog{infinity::app::EmbeddedGames()};
    fs::path root = fs::temp_directory_path() / "infinity-tests" / "data-folder";
    fs::path install = root / "mkw";
    Mkw() {
        fs::remove_all(root);
        Touch(install / "setup" / "src" / "tools" / "prepare" / "prepare.py");
        for (const char *program : {"mkw.exe", "mkw"}) Touch(install / program);
    }
    // The game built there, as its setup leaves it when the copy is read where it is.
    void Build(const fs::path &data) const {
        for (const char *f : {"exefs/main", "mkwgame.dll", "mkwgame.so", "mkwgame.id", "spirv/shaders.pack"}) Touch(data / f);
    }
    void Save(const fs::path &data) const { Touch(data / "profile" / "account.uid"); }
    InstallFacts Look(const RecompPaths &paths = {}) const { return InspectInstall(*catalog.Find("mkw"), install, paths); }
    std::string Env(const InstallFacts &facts, const char *name) const {
        std::string error;
        const auto spec = BuildStartCommand(facts, {}, &error);
        REQUIRE_MESSAGE(spec, error);
        const auto it = spec->env.find(name);
        return it == spec->env.end() ? std::string() : it->second;
    }
};

bool Is(const std::string &text, const fs::path &path) { return !text.empty() && SamePath(platform::FromUtf8(text), path); }

class MemoryStore final : public ILibraryStore {
  public:
    std::vector<LibraryEntry> Load() override { return entries; }
    bool Save(const std::vector<LibraryEntry> &list) override {
        entries = list;
        return true;
    }
    std::vector<LibraryEntry> entries;
};

class NoProbe final : public system::ISystemProbe {
  public:
    system::SystemReport Scan() override { return {}; }
    std::unique_ptr<system::IRunner> MakeRunner(const system::RunnerInfo &) override { return nullptr; }
};

class NoDownloads final : public system::IDownloader {
  public:
    system::DownloadResult Download(const system::DownloadRequest &, const ProgressHandler &, const std::atomic<bool> &) override { return {}; }
};

class NoProcesses final : public system::IProcessLauncher {
  public:
    int started = 0;
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &, LineHandler, std::string *) override {
        ++started;
        return nullptr;
    }
};

} // namespace

TEST_CASE("data: a new install of ours, and Recomp Launcher's, keep it in recompdata") {
    const Mkw mkw;
    const InstallFacts fresh = mkw.Look();
    CHECK(SamePath(fresh.Places().Data(), mkw.install / "recompdata"));
    CHECK_FALSE(fresh.set_up);
    mkw.Build(mkw.install / "recompdata");
    mkw.Save(mkw.install / "recompdata");
    const InstallFacts played = mkw.Look();
    CHECK(SamePath(played.Places().Data(), mkw.install / "recompdata"));
    CHECK(played.saves_places.empty());
    CHECK(Is(mkw.Env(played, "RECOMPLAUNCHER_DATA"), mkw.install / "recompdata"));
    CHECK(mkw.Env(played, "MKW_GAME_DIR").empty()); // the game may still choose its folder itself
}

TEST_CASE("data: a game played on its own, then picked, is started on the saves and the build it has") {
    const Mkw mkw;
    mkw.Build(mkw.install);
    mkw.Save(mkw.install);
    Touch(mkw.install / "mkw.ini", "[ui]\nshell = native\n");
    const InstallFacts facts = mkw.Look();
    CHECK(SamePath(facts.Places().Data(), mkw.install));
    CHECK(facts.saves_places.empty());
    CHECK(SamePath(facts.ModsDir(), mkw.install / "mods")); // the mods, settings and sign-in follow
    CHECK(SamePath(facts.Places().Path("{player_folder}"), mkw.install / "profile"));
#ifdef _WIN32 // the built-in manifest names the Windows build's files
    CHECK(facts.set_up);
#endif
    CHECK(Is(mkw.Env(facts, "RECOMPLAUNCHER_DATA"), mkw.install));
    CHECK_FALSE(fs::exists(mkw.install / "recompdata")); // none made beside it
    SUBCASE("built, not played yet") {
        fs::remove_all(mkw.install / "profile");
        CHECK(SamePath(mkw.Look().Places().Data(), mkw.install));
    }
    SUBCASE("an empty recompdata an older launcher made changes nothing") {
        fs::create_directories(mkw.install / "recompdata" / "profile");
        CHECK(SamePath(mkw.Look().Places().Data(), mkw.install));
        CHECK(mkw.Look().saves_places.empty());
    }
}

TEST_CASE("data: the folder chosen in the game is followed, and one chosen in the launcher wins over it") {
    const Mkw mkw;
    const fs::path games = mkw.root / "games dir", other = mkw.root / "other";
    mkw.Save(games);
    mkw.Save(mkw.install / "recompdata");
    fs::create_directories(other);
    Touch(mkw.install / "mkw.ini", "[launcher]\ngame_dir=" + platform::ToUtf8(games) + "\n");
    const InstallFacts facts = mkw.Look();
    CHECK(SamePath(facts.Places().Data(), games));
    CHECK(facts.saves_places.empty()); // the game says which: nothing to ask
    CHECK(mkw.Env(facts, "MKW_GAME_DIR").empty());

    const InstallFacts chosen = mkw.Look({.program = {}, .mods = {}, .data = other});
    CHECK(SamePath(chosen.Places().Data(), other));
    CHECK(Is(mkw.Env(chosen, "MKW_GAME_DIR"), other));
    CHECK(Is(mkw.Env(chosen, "RECOMPLAUNCHER_DATA"), other));
}

TEST_CASE("data: saves in two folders are asked about before anything starts, and the answer is kept") {
    const Mkw mkw;
    const fs::path ours = mkw.install / "recompdata";
    mkw.Build(mkw.install);
    mkw.Save(mkw.install);
    mkw.Build(ours);
    mkw.Save(ours);
    fs::last_write_time(mkw.install / "profile" / "account.uid", fs::file_time_type::clock::now() - std::chrono::hours(48));
    const InstallFacts facts = mkw.Look();
    REQUIRE(facts.saves_places.size() == 2);
    CHECK(SamePath(facts.saves_places[0].data, ours)); // the newest first
    CHECK(facts.saves_places[0].last_used - facts.saves_places[1].last_used > 47 * 3600);
    CHECK(facts.saves_places[0].last_used > 1700000000);

    MemoryStore store;
    LibraryEntry e;
    e.game_id = "mkw";
    e.install = mkw.install;
    e.origin = LibraryEntry::Origin::Folder;
    store.entries.push_back(e);
    GameLibrary library(mkw.catalog, store, mkw.root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    NoProcesses processes;
    GameService service(library, probe, downloads, processes, mkw.root / "data");
    std::string error;
    CHECK_FALSE(service.Play("mkw", {}, &error));
    CHECK(error == "data-choice");
    CHECK_FALSE(service.StartSetup("mkw", {}, {}, false, &error));
    CHECK(error == "data-choice");
    CHECK(processes.started == 0);

    REQUIRE(service.SetPaths("mkw", {.program = {}, .mods = {}, .data = mkw.install}, &error));
    CHECK(service.Find("mkw")->facts.saves_places.empty());
    CHECK(SamePath(service.Find("mkw")->facts.Places().Data(), mkw.install));
    CHECK(SamePath(ReadLibraryJson(WriteLibraryJson(store.entries)).front().paths.data, mkw.install));
}

TEST_CASE("data: a folder that is not there is said, never made again empty") {
    const Mkw mkw;
    const fs::path away = mkw.root / "unplugged" / "mkw data";
    const InstallFacts chosen = mkw.Look({.program = {}, .mods = {}, .data = away});
    CHECK(SamePath(MissingData(chosen), away));
    (void)mkw.Env(chosen, "RECOMPLAUNCHER_DATA");
    CHECK_FALSE(fs::exists(away));

    Touch(mkw.install / "mkw.ini", "game_dir=" + platform::ToUtf8(away) + "\n"); // as the game recorded it
    CHECK(SamePath(MissingData(mkw.Look()), away));
    fs::create_directories(away.parent_path()); // its disk is back: the game makes the folder itself
    CHECK(MissingData(mkw.Look()).empty());

    MemoryStore store;
    LibraryEntry e;
    e.game_id = "mkw";
    e.install = mkw.install;
    e.paths.data = away;
    store.entries.push_back(e);
    GameLibrary library(mkw.catalog, store, mkw.root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    NoProcesses processes;
    GameService service(library, probe, downloads, processes, mkw.root / "data");
    std::string error;
    CHECK_FALSE(service.Play("mkw", {}, &error));
    CHECK(error == "data-missing");
    CHECK(processes.started == 0);
}

TEST_CASE("data: MK8-online's portable folder is used once it holds a game, and passed to it") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "data-mk8";
    fs::remove_all(root);
    for (const char *f : {"Launcher.exe", "portable.txt"}) Touch(root / f);
    CHECK(SamePath(InspectInstall(*catalog.Find("mk8"), root).Places().Data(), root / "recompdata"));
    const fs::path data = root / "portable" / "data";
    Touch(data / "candidate.json", "{}");
    Touch(data / "user-no-mii" / "save" / "a.dat");
    const InstallFacts facts = InspectInstall(*catalog.Find("mk8"), root);
    CHECK(SamePath(facts.Places().Data(), data));
    CHECK(facts.set_up);
    const auto spec = BuildStartCommand(facts, {}, nullptr);
    REQUIRE(spec);
    const auto at = std::find(spec->args.begin(), spec->args.end(), "--data-dir");
    REQUIRE(at != spec->args.end());
    REQUIRE(std::next(at) != spec->args.end());
    CHECK(Is(*std::next(at), data));
}

TEST_CASE("data: a game that keeps nothing in recompdata never gets an empty one") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    CHECK(catalog.Find("mkw")->UsesData());
    CHECK(catalog.Find("mk8")->UsesData());
    for (const char *id : {"mtf", "dread", "goldeneye", "starfox"}) CHECK_FALSE(catalog.Find(id)->UsesData());
    const fs::path root = fs::temp_directory_path() / "infinity-tests" / "data-mtf";
    fs::remove_all(root);
    Touch(root / "mtf-recomp.exe");
    const InstallFacts facts = InspectInstall(*catalog.Find("mtf"), root);
    REQUIRE(BuildStartCommand(facts, {}, nullptr));
    CHECK_FALSE(fs::exists(root / "recompdata"));
    // an older launcher's library names one that is not there: no reason not to start
    CHECK(MissingData(InspectInstall(*catalog.Find("mtf"), root, {.program = {}, .mods = {}, .data = root / "recompdata"})).empty());
}
