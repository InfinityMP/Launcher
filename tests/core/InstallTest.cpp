#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameCommands.h"
#include "core/games/InstallInspector.h"
#include "core/games/Library.h"
#include "core/games/Placeholders.h"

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

TEST_CASE("a newer mod the player has is kept; an older or unknown one is replaced") {
    CHECK(VersionNewer("2.0.15", "2.0.9"));
    CHECK_FALSE(VersionNewer("2.0.9", "2.0.15"));
    CHECK_FALSE(VersionNewer("2.0.15", "2.0.15"));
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
    const auto copied = BuildPrepareCommand(facts, nup, 0, false, nullptr);
    REQUIRE(copied);
    CHECK(copied->args == std::vector<std::string>{"prep.py", "--recomplauncher", "--source=" + nup.string(), "--romfs", "copy"});
    const auto linked = BuildPrepareCommand(facts, nup, 0, true, nullptr);
    REQUIRE(linked);
    CHECK(linked->args == std::vector<std::string>{"prep.py", "--source=" + nup.string(), "--romfs", "link"});
}
