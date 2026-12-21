#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/InstallInspector.h"
#include "core/games/Library.h"
#include "core/games/Placeholders.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core::games;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

void Touch(const fs::path &file, const std::string &text = "x") {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

} // namespace

TEST_CASE("placeholders, as Recomp Launcher has them") {
    const fs::path install = fs::temp_directory_path() / "games" / "mkw";
    Placeholders p(install);
    p.Input("game", fs::path("dumps") / "mkw.nup").Set("jobs", "8");
    CHECK(p.Expand("--source={input:game}") == "--source=" + (fs::path("dumps") / "mkw.nup").string());
    CHECK(p.Expand("{jobs} {unknown}") == "8 {unknown}");
    CHECK(p.Path("{data}/mkw.ini") == (install / "recompdata" / "mkw.ini").lexically_normal());
    CHECK(p.Path("mkw.exe") == (install / "mkw.exe").lexically_normal());
}

TEST_CASE("inspect: an upstream Mario Kart World install, set up, without our mod") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-mkw");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw.exe"]},
                                    "prepare":{"program":["x"],"done":["{data}/mkwgame.dll","{data}/mkwgame.id"]}})");
    Touch(dir / "recompdata" / "mkwgame.dll");
    const InstallFacts half = InspectInstall(catalog, dir / "recompdata"); // the inner folder, picked by the player
    REQUIRE(half.game);
    CHECK(half.game->Id() == "mkw");
    CHECK(half.install == dir);
    CHECK(half.accepted);
    CHECK_FALSE(half.set_up);
    Touch(dir / "recompdata" / "mkwgame.id");
    fs::create_directories(dir / "recompdata" / "mods" / "mkwmp");
    const InstallFacts full = InspectInstall(catalog, dir);
    CHECK(full.set_up);
    CHECK(full.mod_installed);
}

TEST_CASE("inspect: upstream Mario Tennis Fever needs our build swapped in") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-mtf");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"rafael-fj/mtf-recompiled","start":{"program":["mtf-recomp.exe"]}})");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    CHECK(facts.game->Id() == "mtf");
    CHECK_FALSE(facts.accepted);
    CHECK(facts.needs_swap);
}

TEST_CASE("inspect: upstream's Overbright is not ours, whatever version it says") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-overbright");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"j0braun/overbright","start":{"program":["game.exe","game"]}})");
    Touch(dir / "VERSION", catalog.Find("overbright")->infinity.version);
    Touch(dir / "overbright.exe");
    Touch(dir / "game.exe");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    CHECK(facts.game->Id() == "overbright");
    CHECK_FALSE(facts.accepted);
    CHECK(facts.needs_swap);
}

TEST_CASE("inspect: Star Fox by its files, and its version; an unknown folder is nothing") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-starfox");
    Touch(dir / "recomp" / "VERSION", "1.2.4\n");
    Touch(dir / "recomp" / "launcher" / "preparer.py");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    CHECK(facts.game->Id() == "starfox");
    CHECK(facts.version == "1.2.4");
    CHECK(facts.accepted);
    CHECK_FALSE(facts.set_up);
    CHECK(InspectInstall(catalog, Fresh("inspect-nothing")).game == nullptr);
}

TEST_CASE("inspect: MK8-online put by its own installer, its data where its mk8-online.json says") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-mk8-installed");
    const fs::path app = dir / "MK8-online", home = dir / "MK8-online-data";
    Touch(app / "Launcher.exe");
    Touch(app / "Uninstall.exe");
    Touch(app / "mk8-online.json", R"({"home":")" + infinity::core::platform::ToUtf8(fs::path(home.generic_u8string())) + R"("})");
    const InstallFacts half = InspectInstall(catalog, app);
    REQUIRE(half.game);
    CHECK(half.game->Id() == "mk8");
    CHECK(half.installed);
    CHECK(half.Places().Data() == (home / "data").lexically_normal());
    CHECK_FALSE(half.set_up);
    Touch(home / "data" / "candidate.json");
    CHECK(InspectInstall(catalog, app).set_up);
    // the portable build keeps {data} in the install
    const fs::path portable = Fresh("inspect-mk8-portable");
    Touch(portable / "Launcher.exe");
    Touch(portable / "portable.txt");
    const InstallFacts p = InspectInstall(catalog, portable);
    REQUIRE(p.game);
    CHECK(p.Places().Data() == (portable / "recompdata").lexically_normal());
    CHECK(Placeholders(app).Expand("{json:mk8-online.json:home}|{json:none.json:home}") ==
          infinity::core::platform::ToUtf8(fs::path(home.generic_u8string())) + "|{json:none.json:home}");
}

TEST_CASE("inspect: a supported build starts as our manifest says now, whatever an earlier setup left in its folder") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-mk8-stale");
    Touch(dir / "Launcher.exe");
    Touch(dir / "portable.txt");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"Vnnc1/MK8-online","start":{"program":["Launcher.exe"],"args":["--an-old-flag"]}})");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    CHECK(facts.game->Id() == "mk8");
    const auto &args = facts.Manifest().start.args;
    CHECK(std::find(args.begin(), args.end(), "--an-old-flag") == args.end());
    CHECK(std::find(args.begin(), args.end(), "--data-dir") != args.end());
}

// The Steam Deck's: its AppImage unpacked has AppRun and no mkw.exe, and it was set up again and again.
TEST_CASE("inspect: a Mario Kart World AppImage, unpacked and set up, is installed and starts by its AppRun") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-mkw-appimage");
    const std::string own = R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["AppRun"],"env":{"MKW_START_SCREEN":"skip"}},
          "prepare":{"program":["AppRun"],"done":["{data}/mkwgame.so"]}})";
    Touch(dir / "recomplauncher.json", own);
    Touch(dir / "AppRun");
    Touch(dir / "recompdata" / "mkwgame.so");
    InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    CHECK(facts.installed);
    CHECK(facts.set_up);
    CHECK(facts.Program().filename() == "AppRun");
    const auto play = BuildStartCommand(facts, {}, nullptr);
    REQUIRE(play);
    CHECK(fs::path(play->program).filename() == "AppRun");
    // a program only the build itself names counts too
    fs::rename(dir / "AppRun", dir / "mkw-next");
    std::string other = own;
    other.replace(other.find("AppRun"), 6, "mkw-next");
    Touch(dir / "recomplauncher.json", other);
    facts = InspectInstall(catalog, dir);
    CHECK(facts.installed);
    CHECK(facts.Program().filename() == "mkw-next");
}

TEST_CASE("the library file, written and read back") {
    LibraryEntry e;
    e.game_id = "mkw";
    e.install = fs::path("games") / "Infinity Library" / "mkw";
    e.origin = LibraryEntry::Origin::RecompLauncher;
    e.copy = "mkw.nup";
    e.runner = "native";
    const auto back = ReadLibraryJson(WriteLibraryJson({e}));
    REQUIRE(back.size() == 1);
    CHECK(back[0].game_id == "mkw");
    CHECK(back[0].install == e.install);
    CHECK(back[0].origin == LibraryEntry::Origin::RecompLauncher);
    CHECK(back[0].runner == "native");

    const fs::path dir = Fresh("library");
    JsonLibraryStore store(dir / "library.json");
    CHECK(store.Save({e, e}));
    CHECK(store.Load().size() == 2);
}

TEST_CASE("the library file keeps the player's own places; an older file has none") {
    LibraryEntry e;
    e.game_id = "mtf";
    e.install = fs::path("games") / "mtf";
    e.paths.program = fs::path("elsewhere") / "mtf-recomp.exe";
    e.paths.mods = fs::path("mods");
    e.paths.data = fs::path("saves") / "mtf";
    const auto back = ReadLibraryJson(WriteLibraryJson({e}));
    REQUIRE(back.size() == 1);
    CHECK(back[0].paths == e.paths);

    e.paths.mods.clear();
    const std::string text = WriteLibraryJson({e});
    CHECK(text.find("\"mods\"") == std::string::npos); // only those set are written
    CHECK(ReadLibraryJson(text)[0].paths.mods.empty());

    const auto old = ReadLibraryJson(R"({"format":1,"games":[{"game":"mkw","install":"C:/mkw","origin":"folder"}]})");
    REQUIRE(old.size() == 1);
    CHECK(old[0].paths == RecompPaths{});
}

TEST_CASE("inspect: the player's own program, mods folder and data folder") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &mkw = *catalog.Find("mkw");
    const fs::path dir = Fresh("inspect-own-places");
    const fs::path install = dir / "install", elsewhere = dir / "elsewhere";
    Touch(install / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw.exe"]},
          "prepare":{"program":["x"],"done":["{data}/mkwgame.dll"]}})");
    const InstallFacts plain = InspectInstall(mkw, install);
    CHECK_FALSE(plain.installed);
    CHECK_FALSE(plain.set_up);
    CHECK_FALSE(plain.mod_installed);

    // the program: the player's, in place of start.program's (missing: not installed)
    Touch(elsewhere / "bin" / "my-mkw.exe");
    RecompPaths own;
    own.program = elsewhere / "bin" / "my-mkw.exe";
    InstallFacts facts = InspectInstall(mkw, install, own);
    CHECK(facts.installed);
    CHECK(facts.Program() == own.program.lexically_normal());
    const auto start = BuildStartCommand(facts, {}, nullptr);
    REQUIRE(start);
    CHECK(fs::path(start->program) == own.program.lexically_normal());
    CHECK(fs::path(start->cwd) == (elsewhere / "bin").lexically_normal());
    own.program = elsewhere / "gone.exe";
    CHECK_FALSE(InspectInstall(mkw, install, own).installed);
    own.program.clear();

    // the data: {data} is there (the setup's done files, the game's environment)
    own.data = elsewhere / "data";
    Touch(own.data / "mkwgame.dll");
    facts = InspectInstall(mkw, install, own);
    CHECK(facts.set_up);
    CHECK(facts.Places().Path("{data}/x") == (own.data / "x").lexically_normal());
    CHECK(facts.ModsDir() == (own.data / "mods").lexically_normal()); // the mods follow the data unless set apart

    // the mods: the Infinity mod is looked for there, its version read there
    own.mods = elsewhere / "my-mods";
    Touch(own.mods / "mkwmp" / "mod.json", R"({"version":"9.9.9"})");
    facts = InspectInstall(mkw, install, own);
    CHECK(facts.mod_installed);
    CHECK(facts.mod_version == "9.9.9");
    CHECK_FALSE(ModNeedsInstall(facts));
    CHECK_FALSE(InspectInstall(mkw, install).mod_installed);
}

TEST_CASE("a newer mod the player has is kept; an older or unknown one is replaced") {
    CHECK(VersionNewer("2.0.15", "2.0.9"));
    CHECK_FALSE(VersionNewer("2.0.9", "2.0.15"));
    CHECK_FALSE(VersionNewer("2.0.15", "2.0.15"));
    CHECK(VersionNewer("0.2.0", "0.2.0-rc.6")); // a release is newer than its pre-releases
    CHECK_FALSE(VersionNewer("0.2.0-rc.6", "0.2.0"));
    CHECK(VersionNewer("0.2.0-rc.6", "0.2.0-rc.5"));
    CHECK(VersionNewer("0.2.1-rc.1", "0.2.0"));
    CHECK_FALSE(VersionNewer("", ""));
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("mod-version");
    InstallFacts facts = InspectInstall(*catalog.Find("mkw"), dir);
    CHECK(ModNeedsInstall(facts)); // none
    Touch(dir / "recompdata" / "mods" / "mkwmp" / "mod.json", R"({"version":"2.0.9"})");
    CHECK(ModNeedsInstall(InspectInstall(*catalog.Find("mkw"), dir)));
    Touch(dir / "recompdata" / "mods" / "mkwmp" / "mod.json", R"({"version":"2.1.0"})");
    facts = InspectInstall(*catalog.Find("mkw"), dir);
    CHECK(facts.mod_version == "2.1.0");
    CHECK_FALSE(ModNeedsInstall(facts));
}

TEST_CASE("inspect: Mario Kart World set up with its copy read where it is (no romfs here)") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-mkw-in-place");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw.exe"]},
          "prepare":{"program":["x"],"done":["{data}/recomplauncher-ready","{data}/romfs","{data}/mkwgame.dll"]}})");
    Touch(dir / "mkw.exe");
    CHECK_FALSE(InspectInstall(catalog, dir).set_up);
    Touch(dir / "recompdata" / "mkwgame.dll");
    CHECK(InspectInstall(catalog, dir).set_up); // romfs and the Recomp Launcher marker are the copy's, not needed
}

TEST_CASE("prepare: the copy read where it is drops the copy's arguments for the link's") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("prepare-mkw-in-place");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw.exe"]},
          "inputs":[{"id":"game","label":"x","formats":[{"type":"file","extensions":["nup"]}]}],
          "prepare":{"program":["py.exe"],"args":["prep.py","--recomplauncher","--source={input:game}","--romfs","copy"],
                     "done":["{data}/x"],"keeps_copy":true}})");
    Touch(dir / "py.exe");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    const fs::path nup = fs::path("\\\\nas\\games") / "mkw.nup";
    const auto copied = BuildPrepareCommand(facts, nup, {}, 0, false, nullptr);
    REQUIRE(copied);
    CHECK(copied->args == std::vector<std::string>{"prep.py", "--recomplauncher", "--source=" + nup.string(), "--romfs", "copy"});
    const auto linked = BuildPrepareCommand(facts, nup, {}, 0, true, nullptr);
    REQUIRE(linked);
    CHECK(linked->args == std::vector<std::string>{"prep.py", "--source=" + nup.string(), "--romfs", "link"});
}

TEST_CASE("prepare: in place, an AppImage's setup runs its python itself (AppRun needs the --recomplauncher it drops)") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("prepare-mkw-in-place-apprun");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw"]},
          "inputs":[{"id":"game","label":"x","formats":[{"type":"file","extensions":["nup"]}]}],
          "prepare":{"program":["AppRun"],"args":["--recomplauncher","--source={input:game}","--game","{data}","--romfs","copy","--port","0.1.26"],
                     "done":["{data}/x"],"keeps_copy":true}})");
    Touch(dir / "AppRun");
    const fs::path nup = fs::path("/run/user/1000/kio-fuse-x/smb/nas/games") / "mkw.nup";
    {
        const InstallFacts facts = InspectInstall(catalog, dir);
        REQUIRE(facts.game);
        const auto copied = BuildPrepareCommand(facts, nup, {}, 0, false, nullptr);
        REQUIRE(copied);
        CHECK(fs::path(copied->program).filename() == "AppRun"); // the copy: Recomp Launcher's way, as it is
        CHECK(copied->args.front() == "--recomplauncher");
        const auto no_python = BuildPrepareCommand(facts, nup, {}, 0, true, nullptr);
        REQUIRE(no_python);
        CHECK(fs::path(no_python->program).filename() == "AppRun"); // no setup python here: the manifest's program
    }
    Touch(dir / "setup" / "python" / "bin" / "python3");
    const InstallFacts facts = InspectInstall(catalog, dir);
    const auto linked = BuildPrepareCommand(facts, nup, {}, 0, true, nullptr);
    REQUIRE(linked);
    CHECK(fs::path(linked->program).filename() == "python3");
    const std::string install = facts.Places().Expand("{install}"), data = facts.Places().Expand("{data}");
    CHECK(linked->args == std::vector<std::string>{"-I", install + "/setup/src/tools/prepare/prepare.py", "--runtime", install, "--source=" + nup.string(),
                                                   "--game", data, "--port", "0.1.26", "--romfs", "link"});
    CHECK(linked->env.at("LD_LIBRARY_PATH") == install + "/lib");
    CHECK(linked->env.at("RECOMPLAUNCHER") == "1");
}

TEST_CASE("prepare: the setup's other files go where their inputs are named; an optional one not given is left out") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("prepare-several-inputs");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mkw.exe"]},
          "inputs":[{"id":"game","label":"x","formats":[{"type":"file","extensions":["nsp"]}]},
                    {"id":"update","label":"The update","formats":[{"type":"file","extensions":["nsp"]}]},
                    {"id":"dlc1","label":"A DLC","optional":true,"formats":[{"type":"file","extensions":["nsp"]}]}],
          "prepare":{"program":["py.exe"],"args":["--base={input:game}","--update={input:update}","--dlc={input:dlc1}"],
                     "done":["{data}/x"],"keeps_copy":true}})");
    Touch(dir / "py.exe");
    const InstallFacts facts = InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    const fs::path base = fs::path("base.nsp"), update = fs::path("update.nsp"), dlc = fs::path("dlc.nsp");
    const auto all = BuildPrepareCommand(facts, base, {{"update", update}, {"dlc1", dlc}}, 0, false, nullptr);
    REQUIRE(all);
    CHECK(all->args == std::vector<std::string>{"--base=base.nsp", "--update=update.nsp", "--dlc=dlc.nsp"});
    const auto no_dlc = BuildPrepareCommand(facts, base, {{"update", update}}, 0, false, nullptr);
    REQUIRE(no_dlc);
    CHECK(no_dlc->args == std::vector<std::string>{"--base=base.nsp", "--update=update.nsp"});
    std::string error;
    CHECK_FALSE(BuildPrepareCommand(facts, base, {}, 0, false, &error)); // the update is needed
    CHECK(error == "the setup needs The update");
    const auto rebuild = BuildPrepareCommand(facts, {}, {}, 0, false, nullptr); // the copy kept: nothing named
    REQUIRE(rebuild);
    CHECK(rebuild->args.empty());
}

TEST_CASE("placeholders: {exe} and {lib} follow the build installed") {
    Placeholders p(fs::temp_directory_path() / "games" / "diablo3");
#if defined(_WIN32)
    CHECK(p.Expand("bin/x{exe} lasgame{lib}") == "bin/x.exe lasgame.dll");
#else
    CHECK(p.Expand("bin/x{exe} lasgame{lib}") == "bin/x lasgame.so");
#endif
    CHECK(p.BuildFor(true).Expand("x{exe} y{lib}") == "x.exe y.dll");
    CHECK(p.BuildFor(false).Expand("x{exe} y{lib}") == "x y.so");
}

TEST_CASE("inspect: a mod bringing every system's program starts the one of the build installed") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = Fresh("inspect-exe-placeholder");
    Touch(dir / "recomplauncher.json", R"({"format":1,"repo":"adriadam10/mkw-recomp","start":{"program":["mods/mp/starter{exe}"]}})");
    Touch(dir / "mods" / "mp" / "starter.exe");
    Touch(dir / "mods" / "mp" / "starter");
    auto program = [&] { return InspectInstall(catalog, dir).Program().filename().string(); };
#if defined(_WIN32)
    CHECK(program() == "starter.exe"); // Windows runs Windows builds only
#else
    CHECK(program() == "starter.exe"); // no word from the package, both there: a build from before Linux ones, through Proton
    Touch(dir / kBuildMarker, "linux-x64\n");
    CHECK(program() == "starter");
    Touch(dir / kBuildMarker, "windows-x64\n");
    CHECK(program() == "starter.exe");
    fs::remove(dir / kBuildMarker);
    fs::remove(dir / "mods" / "mp" / "starter.exe");
    CHECK(program() == "starter"); // only this system's
#endif
}

TEST_CASE("exit codes: \"setup\" asks for the game to be set up again, and is no crash") {
    InstallFacts facts;
    facts.manifest = RecompManifest{};
    facts.manifest->exit_codes = {{"75", "setup"}, {"3", "ok"}, {"9", "The game files are damaged."}};
    CHECK(WantsSetup(facts, 75));
    CHECK(IsNormalExit(facts, 75));
    CHECK(ExitMessage(facts, 75).empty());
    CHECK_FALSE(WantsSetup(facts, 3));
    CHECK_FALSE(WantsSetup(facts, 9));
    CHECK_FALSE(IsNormalExit(facts, 9));
    CHECK_FALSE(WantsSetup(facts, 0));
}
