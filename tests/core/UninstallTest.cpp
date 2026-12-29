#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <thread>

#include "OurGames.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameService.h"
#include "core/games/GameShelf.h"
#include "core/games/Uninstall.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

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
    std::unique_ptr<system::IProcess> Start(const system::ProcessSpec &, LineHandler, std::string *) override { return nullptr; }
};

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file) << text;
}

std::string JsonPath(const fs::path &p) {
    std::string out;
    for (const char c : platform::ToUtf8(p)) out += c == '\\' ? std::string("\\\\") : std::string(1, c);
    return out;
}

bool Has(const std::vector<fs::path> &list, const fs::path &p) {
    return std::any_of(list.begin(), list.end(), [&](const fs::path &q) { return PathWithin(q, p) && PathWithin(p, q); });
}

LibraryGame Listed(const IGameCatalog &catalog, const char *id, const fs::path &install, LibraryEntry::Origin origin) {
    LibraryGame g;
    g.entry.game_id = id;
    g.entry.install = install;
    g.entry.origin = origin;
    g.facts = InspectInstall(*catalog.Find(id), install);
    return g;
}

// Mario Kart World installed by Infinity: its program, its build, a save, and the copy it was set up from beside it.
struct MkwInstall {
    fs::path root = Fresh("uninstall");
    fs::path install = root / "mkw", copy = root / "copies" / "mkw.nsp", other = root / "other" / "keep.txt";
    fs::path save = install / "recompdata" / "profile";
    MkwInstall() {
        Touch(install / "mkw-recomp.exe");
        Touch(install / "recompdata" / "romfs" / "a.bin");
        Touch(save / "slot0.sav");
        Touch(copy);
        Touch(other);
    }
};

// Where games are installed while it lives, set after the GameLibrary (which sets it anew): the player's own library is never
// the tests' to uninstall from.
struct TestLibrary {
    explicit TestLibrary(const fs::path &root) { GameLibrary::UseLibraryRoot(root); }
    ~TestLibrary() { GameLibrary::UseLibraryRoot({}); }
};

} // namespace

TEST_CASE("add a game: Recomp Launcher's installs to set up first, then the games not installed, then the installed ones") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames(), BuiltInCatalog::Pick::Playable); // Add a game's
    const fs::path root = Fresh("shelf");
    std::vector<LibraryGame> games;
    games.push_back(Listed(catalog, "mtf", root / "mtf", LibraryEntry::Origin::Infinity));             // installed
    games.push_back(Listed(catalog, "dread", root / "dread", LibraryEntry::Origin::RecompLauncher));    // adopted, not set up
    std::vector<FoundInstall> found(2);
    found[0].game = catalog.Find("goldeneye"), found[0].facts.game = found[0].game, found[0].facts.installed = true; // off Home
    found[1].game = catalog.Find("starfox"), found[1].facts.game = found[1].game;                                     // no program

    std::vector<std::string> order;
    for (const ShelfItem &item : ArrangeShelf(catalog, games, found)) order.push_back(item.game->Id());
    CHECK(order == std::vector<std::string>{"dread", "goldeneye", "mkw", "starfox", "mk8", "overbright", "diablo3", "ssbu", "friendsofduty", "mtf"});

    const auto shelf = ArrangeShelf(catalog, games, found);
    CHECK(shelf[0].state == ShelfState::FromRecompLauncher);
    CHECK(shelf[0].listed == &games[1]);
    CHECK(shelf[1].found == &found[0]);
    CHECK(shelf[3].state == ShelfState::NotInstalled);
    CHECK(shelf[9].state == ShelfState::Installed);

    order.clear();
    for (const ShelfItem &item : ArrangeShelf(catalog, games, found, "  mario ")) order.push_back(item.game->Id());
    CHECK(order == std::vector<std::string>{"mkw", "mk8", "mtf"});
    CHECK(ArrangeShelf(catalog, games, found, "zelda").empty());
}

TEST_CASE("uninstall: the install goes, the saves in it stay unless chosen, the copy only when chosen, nothing else") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const MkwInstall mkw;
    LibraryGame game = Listed(catalog, "mkw", mkw.install, LibraryEntry::Origin::Infinity);
    game.entry.copy = mkw.copy;
    const std::vector<fs::path> guarded = {mkw.root / "other"};

    const UninstallPreview preview = PreviewUninstall(game, false, guarded);
    CHECK(preview.copy_blocker.empty());
    CHECK_FALSE(preview.copy_on_network);
    CHECK(preview.saves_blocker.empty());
    REQUIRE(preview.saves.size() == 1);
    CHECK(Has(preview.saves, mkw.save));

    SUBCASE("nothing extra chosen") {
        const UninstallPlan plan = PlanUninstall(preview, {.install = true}, guarded);
        CHECK(Has({plan.install}, mkw.install));
        CHECK(Has(plan.keep, mkw.save));
        CHECK(plan.remove.empty());
        CHECK_FALSE(plan.hide);
        std::string error;
        CHECK(CarryOut(plan, &error));
        CHECK_FALSE(fs::exists(mkw.install / "mkw-recomp.exe"));
        CHECK_FALSE(fs::exists(mkw.install / "recompdata" / "romfs"));
        CHECK(fs::exists(mkw.save / "slot0.sav"));
        CHECK(fs::exists(mkw.copy));
        CHECK(fs::exists(mkw.other));
    }
    SUBCASE("the saves and the copy chosen") {
        const UninstallPlan plan = PlanUninstall(preview, {.install = true, .saves = true, .copy = true}, guarded);
        CHECK(plan.keep.empty());
        CHECK(Has(plan.remove, mkw.copy));
        CHECK(CarryOut(plan, nullptr));
        CHECK_FALSE(fs::exists(mkw.install));
        CHECK_FALSE(fs::exists(mkw.copy));
        CHECK(fs::exists(mkw.copy.parent_path()));
        CHECK(fs::exists(mkw.other));
    }
}

TEST_CASE("uninstall: a Recomp Launcher install stays unless chosen; its saves go only when chosen") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const MkwInstall mkw;
    const LibraryGame game = Listed(catalog, "mkw", mkw.install, LibraryEntry::Origin::RecompLauncher);
    const UninstallPreview preview = PreviewUninstall(game, true, {});
    CHECK(preview.owner == LibraryEntry::Origin::RecompLauncher);
    CHECK(preview.copy_blocker == "unknown"); // Recomp Launcher's setup: Infinity never saw the copy

    UninstallPlan plan = PlanUninstall(preview, {.copy = true}, {});
    CHECK(plan.install.empty());
    CHECK(plan.remove.empty());
    CHECK(plan.hide);
    CHECK(CarryOut(plan, nullptr));
    CHECK(fs::exists(mkw.install / "mkw-recomp.exe"));

    plan = PlanUninstall(preview, {.saves = true}, {});
    CHECK(plan.install.empty());
    CHECK(Has(plan.remove, mkw.save));
    CHECK(CarryOut(plan, nullptr));
    CHECK(fs::exists(mkw.install / "mkw-recomp.exe"));
    CHECK_FALSE(fs::exists(mkw.save));

    plan = PlanUninstall(preview, {.install = true}, {});
    CHECK(Has({plan.install}, mkw.install));
    CHECK(plan.hide);
}

TEST_CASE("uninstall: a folder the player picked stays, with the saves its recomp keeps beside the program") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    // Mario Kart World played on its own for a week, then picked in Add a game: its data is beside mkw.exe
    const fs::path root = Fresh("uninstall-picked"), install = root / "my mkw";
    Touch(install / "mkw.exe");
    Touch(install / "mkw.ini");
    Touch(install / "romfs" / "a.bin");
    Touch(install / "profile" / "slot0.sav");
    const LibraryGame game = Listed(catalog, "mkw", install, LibraryEntry::Origin::Folder);
    const UninstallPreview preview = PreviewUninstall(game, false, {});
    CHECK(preview.owner == LibraryEntry::Origin::Folder);
    CHECK(preview.saves_blocker.empty());
    CHECK(Has(preview.saves, install / "profile"));

    UninstallPlan plan = PlanUninstall(preview, {}, {});
    CHECK(plan.install.empty()); // only forgotten
    CHECK(plan.remove.empty());
    CHECK_FALSE(plan.hide);

    plan = PlanUninstall(preview, {.install = true}, {}); // the folder chosen, the saves not
    CHECK(Has({plan.install}, install));
    CHECK(CarryOut(plan, nullptr));
    CHECK_FALSE(fs::exists(install / "mkw.exe"));
    CHECK_FALSE(fs::exists(install / "romfs"));
    CHECK(fs::exists(install / "profile" / "slot0.sav"));
}

TEST_CASE("uninstall: an install of Infinity's keeps saves wherever its recomp can put them") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path root = Fresh("uninstall-places");
    SUBCASE("beside the program (started by hand) and in the folder chosen in the game") {
        const MkwInstall mkw;
        Touch(mkw.install / "profile" / "slot0.sav");
        Touch(mkw.install / "second" / "profile" / "slot0.sav");
        std::ofstream(mkw.install / "mkw.ini") << "[launcher]\ngame_dir = " << platform::ToUtf8(mkw.install / "second") << "\n";
        const UninstallPreview preview = PreviewUninstall(Listed(catalog, "mkw", mkw.install, LibraryEntry::Origin::Infinity), false, {});
        CHECK(preview.saves.size() == 3);
        CHECK(CarryOut(PlanUninstall(preview, {.install = true}, {}), nullptr));
        CHECK_FALSE(fs::exists(mkw.install / "mkw-recomp.exe"));
        CHECK(fs::exists(mkw.save / "slot0.sav"));
        CHECK(fs::exists(mkw.install / "profile" / "slot0.sav"));
        CHECK(fs::exists(mkw.install / "second" / "profile" / "slot0.sav"));
    }
    SUBCASE("MK8-online's portable folder") {
        for (const char *f : {"Launcher.exe", "portable.txt"}) Touch(root / f);
        const fs::path save = root / "portable" / "data" / "user-no-mii" / "save" / "a.dat";
        Touch(save);
        const UninstallPreview preview = PreviewUninstall(Listed(catalog, "mk8", root, LibraryEntry::Origin::Infinity), false, {});
        CHECK(CarryOut(PlanUninstall(preview, {.install = true}, {}), nullptr));
        CHECK_FALSE(fs::exists(root / "Launcher.exe"));
        CHECK(fs::exists(save));
    }
    SUBCASE("an install whose own manifest names no saves") {
        std::ofstream(root / "recomplauncher.json") << R"({"format":1,"name":"MTF","repo":"InfinityMP/mtf-recompiled","start":{"program":["mtf-recomp.exe"]}})";
        Touch(root / "mtf-recomp.exe");
        Touch(root / "profile" / "save.dat");
        const LibraryGame game = Listed(catalog, "mtf", root, LibraryEntry::Origin::Infinity);
        REQUIRE(game.facts.manifest);
        const UninstallPreview preview = PreviewUninstall(game, false, {});
        CHECK(CarryOut(PlanUninstall(preview, {.install = true}, {}), nullptr));
        CHECK_FALSE(fs::exists(root / "mtf-recomp.exe"));
        CHECK(fs::exists(root / "profile" / "save.dat"));
    }
}

TEST_CASE("uninstall: the settings go only when chosen, by themselves or from a folder of saves that stays") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    SUBCASE("Mario Tennis Fever names its settings file with its saves") {
        const fs::path root = Fresh("uninstall-settings");
        Touch(root / "mtf-recomp.exe");
        Touch(root / "mtf.ini");
        Touch(root / "profile" / "save.dat");
        const UninstallPreview preview = PreviewUninstall(Listed(catalog, "mtf", root, LibraryEntry::Origin::Infinity), false, {});
        CHECK(preview.settings_blocker.empty());
        REQUIRE(preview.settings.size() == 1);
        CHECK(Has(preview.settings, root / "mtf.ini"));
        CHECK_FALSE(Has(preview.saves, root / "mtf.ini")); // one switch for it, not two
        CHECK(Has(preview.saves, root / "profile"));
        SUBCASE("the files alone: both stay") {
            CHECK(CarryOut(PlanUninstall(preview, {.install = true}, {}), nullptr));
            CHECK_FALSE(fs::exists(root / "mtf-recomp.exe"));
            CHECK(fs::exists(root / "mtf.ini"));
            CHECK(fs::exists(root / "profile" / "save.dat"));
        }
        SUBCASE("the files and the saves: the settings stay") {
            CHECK(CarryOut(PlanUninstall(preview, {.install = true, .saves = true}, {}), nullptr));
            CHECK(fs::exists(root / "mtf.ini"));
            CHECK_FALSE(fs::exists(root / "profile"));
        }
        SUBCASE("the settings alone: the game stays") {
            CHECK(CarryOut(PlanUninstall(preview, {.settings = true}, {}), nullptr));
            CHECK(fs::exists(root / "mtf-recomp.exe"));
            CHECK_FALSE(fs::exists(root / "mtf.ini"));
            CHECK(fs::exists(root / "profile" / "save.dat"));
        }
        SUBCASE("all of it") {
            CHECK(CarryOut(PlanUninstall(preview, {.install = true, .saves = true, .settings = true}, {}), nullptr));
            CHECK_FALSE(fs::exists(root));
        }
        SUBCASE("nothing") {
            const UninstallPlan plan = PlanUninstall(preview, {}, {});
            CHECK(plan.install.empty());
            CHECK(plan.remove.empty());
        }
    }
    SUBCASE("GoldenEye keeps its settings file in the folder of its saves") {
        const fs::path root = Fresh("uninstall-settings-within"), user = root / "resources" / "userdata";
        Touch(root / "goldeneye.exe");
        Touch(user / "ge.toml");
        Touch(user / "save.bin");
        const UninstallPreview preview = PreviewUninstall(Listed(catalog, "goldeneye", root, LibraryEntry::Origin::Infinity), false, {});
        REQUIRE(Has(preview.settings, user / "ge.toml"));
        REQUIRE(Has(preview.saves, user));
        SUBCASE("the settings go, the saves stay") {
            CHECK(CarryOut(PlanUninstall(preview, {.install = true, .settings = true}, {}), nullptr));
            CHECK_FALSE(fs::exists(root / "goldeneye.exe"));
            CHECK_FALSE(fs::exists(user / "ge.toml"));
            CHECK(fs::exists(user / "save.bin"));
        }
        SUBCASE("the saves go, the settings stay, the game too") {
            CHECK(CarryOut(PlanUninstall(preview, {.saves = true}, {}), nullptr));
            CHECK(fs::exists(root / "goldeneye.exe"));
            CHECK(fs::exists(user / "ge.toml"));
            CHECK_FALSE(fs::exists(user / "save.bin"));
        }
    }
}

TEST_CASE("uninstall: what a game taken off Home left in Infinity's folder can still be deleted") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const MkwInstall mkw;
    MemoryStore store;
    LibraryEntry e;
    e.game_id = "mkw";
    e.install = mkw.install;
    store.entries.push_back(e);
    GameLibrary library(catalog, store, mkw.root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    NoProcesses processes;
    GameService service(library, probe, downloads, processes, mkw.root / "data");
    const TestLibrary here(mkw.root);
    REQUIRE(service.NewInstallDir("mkw") == mkw.install);
    CHECK_FALSE(service.LeftBehind("mkw")); // listed

    std::string error;
    CHECK(service.Uninstall("mkw", {}, &error)); // only off Home
    CHECK_FALSE(service.Find("mkw"));
    CHECK(fs::exists(mkw.install / "mkw-recomp.exe"));
    CHECK(service.LeftBehind("mkw"));
    CHECK_FALSE(service.LeftBehind("mtf")); // nothing of it there
    CHECK(Has({service.PreviewUninstall("mkw").install}, mkw.install));

    CHECK(service.Uninstall("mkw", {.install = true}, &error));
    CHECK_FALSE(fs::exists(mkw.install / "mkw-recomp.exe"));
    CHECK(fs::exists(mkw.save / "slot0.sav"));
    CHECK(service.LeftBehind("mkw")); // its saves
    CHECK(service.Uninstall("mkw", {.install = true, .saves = true}, &error));
    CHECK_FALSE(fs::exists(mkw.install));
    CHECK_FALSE(service.LeftBehind("mkw"));
    CHECK(fs::exists(mkw.other));
}

TEST_CASE("uninstall: never a drive, a guarded folder or one holding it, nor a copy holding the install") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const MkwInstall mkw;
    CHECK(PathGuarded(mkw.root.root_path(), {}));
#ifdef _WIN32 // a share's root is a root only where \ separates
    CHECK(PathGuarded(fs::path("\\\\server\\share"), {}));
    CHECK_FALSE(PathGuarded(fs::path("\\\\server\\share\\games"), {}));
#endif
    CHECK(PathOnNetwork(fs::path("\\\\192.168.68.91\\games\\Bean")));
    CHECK(PathGuarded(mkw.root, {mkw.root / "other"}));        // it holds a guarded folder
    CHECK_FALSE(PathGuarded(mkw.install, {mkw.root / "other"}));
    CHECK(PathWithin(mkw.save, mkw.install));
    CHECK_FALSE(PathWithin(mkw.root / "mkw2", mkw.install));  // a sibling sharing the name's start

    LibraryGame game = Listed(catalog, "mkw", mkw.install, LibraryEntry::Origin::Infinity);
    game.entry.copy = mkw.root; // the copy is the folder that holds the install
    const UninstallPreview preview = PreviewUninstall(game, false, {});
    CHECK(preview.copy_blocker == "unsafe");
    UninstallPlan plan = PlanUninstall(preview, {.copy = true}, {});
    CHECK(plan.remove.empty());

    plan = PlanUninstall(preview, {.install = true}, {mkw.install}); // the install is another game's
    CHECK(plan.install.empty());

    const auto folders = GuardedFolders(mkw.root / "data", mkw.root / "rl");
    CHECK(Has(folders, mkw.root / "data"));
    CHECK(Has(folders, GameLibrary::DefaultInstallDir("mkw").parent_path()));
}

TEST_CASE("uninstall: the saves a manifest names with a wildcard are found") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path install = Fresh("uninstall-mk8");
    Touch(install / "recompdata" / "user-1" / "save" / "a.dat");
    Touch(install / "recompdata" / "user-no-mii" / "save" / "b.dat");
    Touch(install / "recompdata" / "user-1" / "mk8d.ini");
    Touch(install / "recompdata" / "other" / "save" / "c.dat");
    const InstallFacts facts = InspectInstall(*catalog.Find("mk8"), install);
    const auto saves = FindSaves(facts);
    CHECK(saves.size() == 3);
    CHECK(Has(saves, install / "recompdata" / "user-1" / "save"));
    CHECK(Has(saves, install / "recompdata" / "user-no-mii" / "save"));
    CHECK(Has(saves, install / "recompdata" / "user-1" / "mk8d.ini"));
}

TEST_CASE("uninstall: the game leaves the library; a Recomp Launcher one stays hidden and is offered again") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const MkwInstall mkw;
    const fs::path mtf = mkw.root / "MarioTennisFever", rl = mkw.root / "rl";
    for (const char *f : {"mtf-runtime-manifest.json", "mtf-recomp.exe", "mtf-game.dll", "mtf-install.json"}) Touch(mtf / f);
    Touch(rl / "library.json");
    std::ofstream(rl / "library.json") << R"({"format": 4, "installed": {"mtf-recompiled": {"id": "mtf-recompiled", "repo": "rafael-fj/mtf-recompiled",
        "version": "1.0.2", "path": ")" << JsonPath(mtf) << R"(", "exe": "mtf-recomp.exe"}}})";

    MemoryStore store;
    LibraryEntry e;
    e.game_id = "mkw";
    e.install = mkw.install;
    e.copy = mkw.copy;
    store.entries.push_back(e);
    GameLibrary library(catalog, store, rl);
    NoProbe probe;
    NoDownloads downloads;
    NoProcesses processes;
    GameService service(library, probe, downloads, processes, mkw.root / "data");
    const TestLibrary here(mkw.root / "library"); // empty: nothing of a game is left there
    REQUIRE(service.Find("mkw"));
    REQUIRE(service.Find("mtf")); // adopted from Recomp Launcher

    std::string error;
    CHECK(service.Uninstall("mkw", {.install = true}, &error));
    CHECK(error.empty());
    CHECK_FALSE(service.Find("mkw"));
    CHECK(std::none_of(store.entries.begin(), store.entries.end(), [](const LibraryEntry &x) { return x.game_id == "mkw"; }));
    CHECK_FALSE(fs::exists(mkw.install / "mkw-recomp.exe"));
    CHECK(fs::exists(mkw.save / "slot0.sav"));
    CHECK(fs::exists(mkw.copy));

    CHECK(service.Uninstall("mtf", {}, &error));
    CHECK_FALSE(service.Find("mtf"));
    CHECK(fs::exists(mtf / "mtf-recomp.exe")); // Recomp Launcher's: only forgotten
    service.Refresh();
    CHECK_FALSE(service.Find("mtf"));          // not adopted again
    REQUIRE(service.Found().size() == 1);
    CHECK(service.Found()[0].taken_off);         // Add a game offers it

    CHECK_FALSE(service.Uninstall("mkw", {}, &error));
    CHECK(error == "unknown game");
}

TEST_CASE("mod version: the player's choice is never replaced by the launcher's, and an older one is remembered as held") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const MkwInstall mkw;
    Touch(mkw.install / "mkw.exe");
    Touch(mkw.install / "mkw");
    MemoryStore store;
    LibraryEntry e;
    e.game_id = "mkw";
    e.install = mkw.install;
    store.entries.push_back(e);
    GameLibrary library(catalog, store, mkw.root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    NoProcesses processes;
    GameService service(library, probe, downloads, processes, mkw.root / "data");
    REQUIRE(service.Find("mkw"));

    service.OfferPreReleases("mkw", true);
    CHECK(service.Find("mkw")->entry.pre_releases);
    CHECK(ReadLibraryJson(WriteLibraryJson(store.entries, {})).at(0).pre_releases);

    ReleaseAsset older = service.Find("mkw")->facts.game->infinity.mod->asset, newer = older;
    older.tag = "v1.0.0", newer.tag = "v9.0.0";
    service.ChooseModRelease("mkw", newer, ChosenBy::Launcher);
    service.ChooseModRelease("mkw", older, ChosenBy::PlayerHeld);
    service.ChooseModRelease("mkw", newer, ChosenBy::Launcher);
    REQUIRE(service.Plan("mkw").mod);
    CHECK(service.Plan("mkw").mod->tag == "v1.0.0");

    // a setup with it remembers it, held while the mod in the folder is that version
    std::string error;
    REQUIRE_MESSAGE(service.StartSetup("mkw", mkw.copy, {}, false, &error), error);
    for (int i = 0; i < 500 && service.Setup().phase == SetupSnapshot::Phase::Running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(service.Setup().phase != SetupSnapshot::Phase::Running);
    CHECK(ReadLibraryJson(WriteLibraryJson(store.entries, {})).at(0).mod_held == "1.0.0");
    const fs::path mod = service.Find("mkw")->facts.ModsDir() / "mkwmp";
    Touch(mod / "mod.json", R"({"version": "1.0.0"})");
    service.Refresh();
    CHECK(service.Find("mkw")->facts.mod_held);
    CHECK_FALSE(ModNeedsInstall(service.Find("mkw")->facts));
    Touch(mod / "mod.json", R"({"version": "1.0.1"})"); // another put there since
    service.Refresh();
    CHECK_FALSE(service.Find("mkw")->facts.mod_held);
    CHECK(ModNeedsInstall(service.Find("mkw")->facts));
}

TEST_CASE("setup again: a set-up game builds once more, from files asked for anew; forgotten when left") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const MkwInstall mkw;
    Touch(mkw.install / "mkw.exe"); // the recomp's program
    MemoryStore store;
    LibraryEntry e;
    e.game_id = "mkw";
    e.install = mkw.install;
    e.copy = mkw.copy;
    store.entries.push_back(e);
    GameLibrary library(catalog, store, mkw.root / "no-rl");
    NoProbe probe;
    NoDownloads downloads;
    NoProcesses processes;
    GameService service(library, probe, downloads, processes, mkw.root / "data");
    REQUIRE(service.Find("mkw"));
    REQUIRE(service.Find("mkw")->facts.installed);
    const bool built_before = service.Plan("mkw").build;
    service.RequestRebuild("mkw");
    CHECK(service.Plan("mkw").build);
    CHECK(service.Plan("mkw").needs_copy);
    CHECK_FALSE(service.Plan("mkw").package); // the recomp stays as it is
    service.ForgetRelease("mkw");
    CHECK(service.Plan("mkw").build == built_before);
}

TEST_CASE("NetworkMountType: a folder on a network mount, by the mount table") {
    const std::string mounts = "/dev/nvme0n1p8 / btrfs rw 0 0\n"
                               "/dev/nvme0n1p8 /home ext4 rw 0 0\n"
                               "kio-fuse /run/user/1000/kio-fuse-oCUSDK fuse.kio-fuse rw,nosuid 0 0\n"
                               "//nas/games /mnt/My\\040Games cifs rw 0 0\n"
                               "/dev/sda1 /mnt/My\\040Games/local ext4 rw 0 0\n";
    CHECK(NetworkMountType("/run/user/1000/kio-fuse-oCUSDK/smb/guest@192.168.68.91/games/Diablo.nsp", mounts) == "fuse.kio-fuse");
    CHECK(NetworkMountType("/mnt/My Games/Bean", mounts) == "cifs");
    CHECK(NetworkMountType("/mnt/My Games/local/x", mounts).empty()); // a disk mounted inside the share: the longest decides
    CHECK(NetworkMountType("/home/deck/Games/Diablo.nsp", mounts).empty());
    CHECK(NetworkMountType("/run/user/1000/kio-fuse-oCUSDKx/a", mounts).empty()); // not the same folder
}
