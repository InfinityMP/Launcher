#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/InstallInspector.h"
#include "core/games/RecompLauncherLibrary.h"

using namespace infinity::core::games;

TEST_CASE("the built-in games all parse, and every package is pinned") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    CHECK(catalog.Errors().empty());
    REQUIRE(catalog.All().size() == 13);
    for (const GameDescriptor &g : catalog.All()) {
        CAPTURE(g.Id());
        CHECK_FALSE(g.Name().empty());
        if (g.infinity.stage == GameStage::Soon && g.infinity.packages.empty()) continue; // what it is, no recipe yet (the Forza games)
        CHECK(g.manifest.Input("game") != nullptr);
        CHECK(g.manifest.prepare.has_value());
        REQUIRE(g.infinity.PackageFor(Platform::WindowsX64) != nullptr);
        for (const Package &p : g.infinity.packages)
            for (const ReleaseAsset &a : p.assets) {
                CHECK(a.sha256.size() == 64);
                CHECK(a.size > 0);
            }
        if (g.infinity.mod) CHECK(g.infinity.mod->asset.sha256.size() == 64); // none: online is the recomp's own (MK8-online)
    }
}

TEST_CASE("the catalog knows a game by any of its repos") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    REQUIRE(catalog.Find("mkw"));
    CHECK(catalog.Find("mkw")->manifest.repo == "adriadam10/mkw-recomp");
    CHECK(catalog.FindByRepo("ADRIADAM10/mkw-recomp")->Id() == "mkw");
    CHECK(catalog.FindByRepo("rafael-fj/mtf-recompiled")->Id() == "mtf");
    CHECK(catalog.FindByRepo("SerenityG4K/SpaceAnimalsRecomp")->Id() == "starfox");
    CHECK(catalog.FindByRepo("someone/else") == nullptr);
    CHECK(catalog.Find("mkw")->manifest.settings.size() >= 5);
    CHECK(catalog.Find("starfox")->infinity.protocol == SetupProtocol::StarFoxLines);
    CHECK(catalog.Find("starfox")->infinity.mod->needs_rebuild);
}

TEST_CASE("a broken game file is left out, not fatal") {
    const BuiltInCatalog catalog({{"{}", R"({"id":"x","name":"X","repo":"a/b"})"}, {"{", "{"}});
    CHECK(catalog.All().empty());
    CHECK(catalog.Errors().size() == 2);
}

TEST_CASE("an unpinned package is refused") {
    std::string error;
    CHECK_FALSE(ParseInfinityProfile(
        R"({"id":"x","name":"X","repo":"a/b","packages":{"windows-x64":[{"repo":"a/b","tag":"v1","name":"x.zip"}]}})", &error));
    CHECK(error.find("SHA-256") != std::string::npos);
}

TEST_CASE("Recomp Launcher's library.json") {
    const auto entries = ParseRecompLauncherLibrary(R"({
      "format": 1,
      "installed": {
        "mkw-recomp": { "id": "mkw-recomp", "name": "Mario Kart World Recompiled", "repo": "adriadam10/mkw-recomp",
                        "tag": "v0.1.25", "path": "/games/Recomp Library/mkw-recomp", "exe": "mkw.exe",
                        "set_up": true, "auto_update": true },
        "nopath": { "repo": "x/y" }
      },
      "settings": { "library_dir": "C:\\Recomp Library" }
    })");
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].repo == "adriadam10/mkw-recomp");
    CHECK(entries[0].tag == "v0.1.25");
    CHECK(entries[0].set_up);
    CHECK(entries[0].auto_update);
    CHECK(entries[0].path.filename() == "mkw-recomp");
    CHECK(ParseRecompLauncherLibrary("not json").empty());
}

TEST_CASE("an install the recomp's own setup made (no Recomp Launcher files) is still the game, set up, with its version") {
    namespace fs = std::filesystem;
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const fs::path dir = fs::temp_directory_path() / "infinity-mtf-layout";
    fs::remove_all(dir);
    fs::create_directories(dir / "mods/mtfmp");
    for (const char *f : {"mtf-runtime-manifest.json", "mtf-recomp.exe", "mtf-game.dll"}) std::ofstream(dir / f) << "x";
    std::ofstream(dir / "VERSION") << "1.1.0\n";
    std::ofstream(dir / "mods/mtfmp/mod.json") << R"({"id":"mtfmp","version":"0.2.0"})";
    auto facts = infinity::core::games::InspectInstall(catalog, dir);
    REQUIRE(facts.game);
    CHECK(facts.game->Id() == "mtf");
    CHECK(facts.installed);
    CHECK(facts.version == "1.1.0");
    CHECK_FALSE(facts.set_up); // its setup has not finished: no mtf-install.json yet
    std::ofstream(dir / "mtf-install.json") << "{}";
    facts = infinity::core::games::InspectInstall(catalog, dir);
    CHECK(facts.set_up);
    CHECK(facts.mod_installed);
    CHECK(facts.mod_version == "0.2.0");
    fs::remove_all(dir);
}
TEST_CASE("each Infinity game has its colour") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    CHECK(catalog.Find("mkw")->infinity.accent == 0xFFFFB21Eu);
    CHECK(catalog.Find("mtf")->infinity.accent == 0xFFC8E63Cu);
}

TEST_CASE("a game's tabs still to come, in order, each with its icon") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    for (const char *id : {"mkw", "mtf"}) {
        CAPTURE(id);
        const auto &soon = catalog.Find(id)->infinity.soon_tabs;
        REQUIRE(soon.size() == 2);
        CHECK(soon[0].id == "events");
        CHECK(soon[1].id == "championships");
        CHECK_FALSE(soon[0].icon.empty());
    }
    CHECK(catalog.Find("goldeneye")->infinity.soon_tabs.empty());
}

TEST_CASE("catalog: a game not out yet is built in, never offered; one coming soon is shown, never added") {
    const auto files = infinity::app::EmbeddedGames();
    const BuiltInCatalog all(files), offered(files, BuiltInCatalog::Pick::Playable), soon(files, BuiltInCatalog::Pick::ComingSoon);
    for (const GameDescriptor &g : all.All()) {
        INFO(g.Id());
        const bool coming = g.infinity.stage == GameStage::Soon;
        CHECK((offered.Find(g.Id()) != nullptr) == (!g.infinity.held && !coming));
        CHECK((soon.Find(g.Id()) != nullptr) == (!g.infinity.held && coming));
    }
    CHECK(all.Find("mk8")->infinity.stage == GameStage::Released);
    CHECK(all.Find("mkw")->infinity.stage == GameStage::Released);
    for (const char *id : {"fh2", "fm5", "fh3"}) CHECK(soon.Find(id) != nullptr);
    for (const char *id : {"diablo3", "ssbu", "friendsofduty"}) CHECK(offered.Find(id)->infinity.stage == GameStage::Beta);
}

TEST_CASE("catalog: a game's stage, released when it says none, coming soon when this launcher does not know the word") {
    const auto stage = [](const char *word) {
        const std::string profile = std::string(R"({"id":"x","name":"X","repo":"a/b")") + (*word ? std::string(R"(,"stage":")") + word + "\"" : "") + "}";
        return ParseInfinityProfile(profile, nullptr)->stage;
    };
    CHECK(stage("") == GameStage::Released);
    CHECK(stage("released") == GameStage::Released);
    CHECK(stage("beta") == GameStage::Beta);
    CHECK(stage("soon") == GameStage::Soon);
    CHECK(stage("alpha") == GameStage::Soon);
}

TEST_CASE("catalog: how long a setup takes, and an update that builds only the recomp's own part; a fighting game's mastery") {
    const auto quick = ParseInfinityProfile(R"({"id":"x","name":"X","repo":"a/b","setup_minutes":45,"update_minutes":1,"mastery":true})", nullptr);
    REQUIRE(quick);
    CHECK(quick->setup_minutes == 45);
    CHECK(quick->update_minutes == 1);
    CHECK(quick->mastery);
    const auto plain = ParseInfinityProfile(R"({"id":"x","name":"X","repo":"a/b","setup_minutes":20})", nullptr);
    REQUIRE(plain);
    CHECK(plain->update_minutes == 0); // an update builds as the first setup did
    CHECK_FALSE(plain->mastery);
}
