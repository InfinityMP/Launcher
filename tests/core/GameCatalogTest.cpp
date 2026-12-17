#include <doctest/doctest.h>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/RecompLauncherLibrary.h"

using namespace infinity::core::games;

TEST_CASE("the built-in games all parse, and every package is pinned") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    CHECK(catalog.Errors().empty());
    REQUIRE(catalog.All().size() == 3);
    for (const GameDescriptor &g : catalog.All()) {
        CAPTURE(g.Id());
        CHECK_FALSE(g.Name().empty());
        CHECK(g.manifest.Input("game") != nullptr);
        CHECK(g.manifest.prepare.has_value());
        REQUIRE(g.infinity.PackageFor(Platform::WindowsX64) != nullptr);
        for (const Package &p : g.infinity.packages)
            for (const ReleaseAsset &a : p.assets) {
                CHECK(a.sha256.size() == 64);
                CHECK(a.size > 0);
            }
        REQUIRE(g.infinity.mod.has_value());
        CHECK(g.infinity.mod->asset.sha256.size() == 64);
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
