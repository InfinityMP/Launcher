#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/GameLibrary.h"
#include "core/platform/Paths.h"

namespace fs = std::filesystem;
using namespace infinity::core::games;

namespace {

class MemoryStore final : public ILibraryStore {
  public:
    std::vector<LibraryEntry> Load() override { return entries; }
    bool Save(const std::vector<LibraryEntry> &list) override {
        entries = list;
        ++saves;
        return true;
    }
    std::vector<LibraryEntry> entries;
    int saves = 0;
};

std::string JsonPath(const fs::path &p) {
    std::string s = infinity::core::platform::ToUtf8(p), out;
    for (const char c : s) out += c == '\\' ? std::string("\\\\") : std::string(1, c);
    return out;
}

// Mario Tennis Fever as its own setup leaves it, from upstream's repository, in Recomp Launcher's library (format 4).
struct RecompLauncherWithMtf {
    fs::path root = fs::temp_directory_path() / "infinity-tests" / "rl-adopt";
    fs::path game = root / "MarioTennisFever", rl = root / "rl";
    RecompLauncherWithMtf() {
        fs::remove_all(root);
        fs::create_directories(game);
        fs::create_directories(rl);
        for (const char *f : {"mtf-runtime-manifest.json", "mtf-recomp.exe", "mtf-game.dll", "mtf-install.json"}) std::ofstream(game / f) << "x";
        std::ofstream(game / "VERSION") << "1.0.2\n";
        std::ofstream(rl / "library.json") << R"({"format": 4, "installed": {"mtf-recompiled": {"id": "mtf-recompiled", "repo": "rafael-fj/mtf-recompiled",
            "version": "1.0.2", "path": ")" << JsonPath(game) << R"(", "exe": "mtf-recomp.exe"}}})";
    }
};

} // namespace

TEST_CASE("recomp launcher: its install of a game Infinity knows comes into the list once, as upstream's build to swap") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const RecompLauncherWithMtf setup;
    MemoryStore store;
    GameLibrary library(catalog, store, setup.rl);
    library.Refresh();

    const LibraryGame *mtf = library.Find("mtf");
    REQUIRE(mtf);
    CHECK(mtf->entry.origin == LibraryEntry::Origin::RecompLauncher);
    CHECK(fs::equivalent(mtf->entry.install, setup.game));
    CHECK(mtf->facts.installed);
    CHECK(mtf->facts.repo == "rafael-fj/mtf-recompiled"); // Recomp Launcher's word, the folder having no manifest
    CHECK(mtf->facts.needs_swap);
    CHECK(store.saves == 1);
    CHECK(library.TakeAdopted() == std::vector<std::string>{"mtf"});
    CHECK(library.TakeAdopted().empty());
    CHECK(library.Found().empty());

    library.Refresh(); // already there: not added again
    CHECK(store.saves == 1);
    CHECK(library.TakeAdopted().empty());

    library.Remove("mtf"); // taken off Home: stays off
    library.Refresh();
    CHECK_FALSE(library.Find("mtf"));
    CHECK(library.TakeAdopted().empty());
}

TEST_CASE("recomp launcher: a folder with Infinity's own recomplauncher.json is Infinity's build, whatever its record says") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const RecompLauncherWithMtf setup;
    std::ofstream(setup.game / "recomplauncher.json") << catalog.Find("mtf")->manifest_json;
    MemoryStore store;
    GameLibrary library(catalog, store, setup.rl);
    library.Refresh();
    const LibraryGame *mtf = library.Find("mtf");
    REQUIRE(mtf);
    CHECK(mtf->facts.repo == "InfinityMP/mtf-recompiled");
    CHECK(mtf->facts.accepted);
    CHECK_FALSE(mtf->facts.needs_swap);
}

TEST_CASE("install: a finished setup as the recomp's own record says counts, even when the manifest's list names a file it no longer leaves") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const RecompLauncherWithMtf setup;
    std::string manifest = catalog.Find("mtf")->manifest_json;
    const std::string now = "{install}/mtf-install.json", before = "{install}/shaders.bin";
    REQUIRE(manifest.find(now) != std::string::npos);
    manifest.replace(manifest.find(now), now.size(), before); // as Infinity's 1.1.0 package shipped it
    std::ofstream(setup.game / "recomplauncher.json") << manifest;
    const InstallFacts facts = InspectInstall(*catalog.Find("mtf"), setup.game);
    REQUIRE(facts.manifest);
    CHECK(facts.set_up);
    CHECK(facts.version == "1.0.2"); // its VERSION file, the manifest notwithstanding
}

TEST_CASE("install: Mario Tennis Fever set up from its release package is finished, with nothing its updater adds") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const GameDescriptor &mtf = *catalog.Find("mtf");
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / "mtf-package";
    fs::remove_all(dir);
    fs::create_directories(dir / "installer");
    std::string manifest = mtf.manifest_json; // the 1.1.0 package's own, which waits for a file its setup never makes
    const std::string now = "{install}/mtf-install.json", before = "{install}/shaders.bin";
    REQUIRE(manifest.find(now) != std::string::npos);
    manifest.replace(manifest.find(now), now.size(), before);
    std::ofstream(dir / "recomplauncher.json") << manifest;
    std::ofstream(dir / "VERSION") << "1.1.0\n";
    for (const char *f : {"installer/__init__.py", "MTF-Recomp-Setup.exe"}) std::ofstream(dir / f) << "x"; // no mtf-runtime-manifest.json
    CHECK_FALSE(InspectInstall(mtf, dir).set_up);
    std::ofstream(dir / "mtf-install.json") << "{}"; // written from the first step on: not enough alone
    CHECK_FALSE(InspectInstall(mtf, dir).set_up);
    for (const char *f : {"mtf-recomp.exe", "mtf-game.dll"}) std::ofstream(dir / f) << "x";
    const InstallFacts facts = InspectInstall(mtf, dir);
    CHECK(facts.set_up);
    CHECK(facts.version == "1.1.0");
    fs::remove_all(dir);
}
