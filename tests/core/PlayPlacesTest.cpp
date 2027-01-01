// The servers a game plays on besides Infinity's, as its infinity.json has them: any game's, with no part of the launcher's own.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/PlayPlaces.h"

namespace fs = std::filesystem;
using namespace infinity::core::games;

namespace {

const char *kInfinity = R"({"id":"g","name":"G","repo":"a/g","accepted_repos":["a/g"],"proof":["g.exe"],"other_servers":{"setting":"network","infinity":"main",
    "list":[{"value":"lan","name":"Town Network"},{"value":"none","offline":true},{"value":"later","name":"Not in this version"}]}})";

std::string Manifest(const std::string &settings) {
    return R"({"format":1,"name":"G","repo":"a/g","start":{"program":["g.exe"]},"config":[{"id":"main","format":"ini","file":[{"path":"{install}/g.ini"}]}],"settings":[)" + settings + "]}";
}
const std::string kNetwork = R"({"id":"network","label":"Play on","defaults":{"Online/net":"main"},"choices":[{"label":"I","set":{"Online/net":"main"}},
    {"label":"T","set":{"Online/net":"lan"}},{"label":"No","set":{"Online/net":"none"}}]})";

std::string Shown(const InstallFacts &facts) {
    std::string out;
    for (const PlayPlace &p : PlacesOf(facts)) out += p.server.value + (p.on ? "+ " : "- ");
    return out;
}

} // namespace

TEST_CASE("other servers: a game's own setting picks them, whatever game it is") {
    const fs::path install = fs::temp_directory_path() / "infinity-tests" / "other-servers", file = install / "g.ini";
    const auto text = [&] {
        std::ifstream in(file, std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(in), {}};
    };
    const std::string manifest = Manifest(kNetwork);
    const std::vector<GameFiles> files = {{manifest, kInfinity}};
    const BuiltInCatalog catalog(files);
    REQUIRE_MESSAGE(catalog.Errors().empty(), catalog.Errors().front());
    const auto open = [&](const std::string &own) {
        fs::remove_all(install);
        fs::create_directories(install);
        std::ofstream(install / "g.exe") << "x";
        std::ofstream(install / "recomplauncher.json", std::ios::binary) << own;
        std::ofstream(file, std::ios::binary) << "[Video]\nscale=2\n";
        InstallFacts facts = InspectInstall(catalog, install);
        REQUIRE(facts.game);
        return facts;
    };
    const InstallFacts facts = open(manifest);
    std::string error;
    CHECK(Shown(facts) == "lan- none- "); // on Infinity's; no card for what this version has no choice for
    CHECK(PlacesOf(facts).front().server.name == "Town Network");
    CHECK(PlacesOf(facts).back().server.offline);
    CHECK(PlayAt(facts, "lan", &error));
    CHECK(Shown(facts) == "lan+ none- ");
    CHECK(text().find("scale=2") != std::string::npos); // the rest of the file stays
    CHECK(PlayAt(facts, "none", &error));
    CHECK(Shown(facts) == "lan- none+ ");
    CHECK(PlayAt(facts, "", &error));
    CHECK(Shown(facts) == "lan- none- ");
    const std::string before = text();
    CHECK_FALSE(PlayAt(facts, "later", &error));
    CHECK_FALSE(error.empty());
    CHECK(text() == before);

    // the options are the newest version's, whichever is installed: "since" says from which one on the game knows the setting
    InstallFacts older = open(manifest);
    GameDescriptor game = *older.game;
    game.infinity.other_servers->since = "1.2.0";
    older.game = &game;
    older.version = "1.1.9";
    CHECK(PlacesOf(older).empty());
    CHECK_FALSE(PlayAt(older, "lan", &error));
    older.version = "1.2.0";
    CHECK(Shown(older) == "lan- none- ");
}