// A game library's folder (--library, --check-library): ours, and what a broken one says.
#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "OurGames.h"
#include "core/games/GamePacks.h"

namespace fs = std::filesystem;
using namespace infinity::core;
using namespace infinity::core::games;

namespace {

fs::path Fresh(const char *name) {
    const fs::path dir = fs::temp_directory_path() / "infinity-tests" / name;
    fs::remove_all(dir);
    fs::create_directories(dir);
    return dir;
}

std::string Manifest() { return R"({"format":1,"name":"T","repo":"a/b","start":{"program":["t.exe"]}})"; }
std::string Profile(const std::string &id, const std::string &name) {
    return R"({"id":")" + id + R"(","name":")" + name + R"(","repo":"a/b")" + "}";
}

} // namespace

TEST_CASE("game library: ours is whole, in library.json's order") {
    const PackSet &packs = infinity::app::EmbeddedPacks();
    CHECK(packs.Revision() >= 1);
    REQUIRE(packs.Games().size() == 13);
    CHECK(packs.Games().front().id == "mkw");
    for (const GamePack &g : packs.Games()) {
        CAPTURE(g.id);
        CHECK(ValidPackId(g.id));
        for (const char *kind : {"square", "hero", "logo", "cover"}) CHECK(packs.Art(g.id, kind).starts_with("\x89PNG"));
        CHECK(g.texts.contains("en"));
    }
}

TEST_CASE("game library: an index is refused when it is not one, and its ids are folder names") {
    std::string error;
    CHECK(ParsePackIndex(R"({"format":1,"revision":3,"games":["mkw","mk8"]})", &error)->games.size() == 2);
    for (const char *bad : {"", "[]", R"({"format":2,"revision":3,"games":["mkw"]})", R"({"format":1,"games":["mkw"]})", R"({"format":1,"revision":3,"games":[]})",
                            R"({"format":1,"revision":3,"games":["../x"]})", R"({"format":1,"revision":3,"games":[{"id":"a/b"}]})",
                            R"({"format":1,"revision":3,"games":["mkw","mkw"]})"}) {
        CAPTURE(bad);
        CHECK_FALSE(ParsePackIndex(bad, &error));
    }
}

TEST_CASE("game library: a folder of the developer's says what is wrong with it") {
    std::vector<std::string> errors;
    const fs::path dir = Fresh("packs-folder");
    CHECK(ReadPackFolder(dir, &errors).Games().empty());
    CHECK(errors.size() == 1);
    errors.clear();
    std::ofstream(dir / "library.json") << R"({"format":1,"revision":3,"games":["one","two"]})";
    fs::create_directories(dir / "one");
    std::ofstream(dir / "one" / "recomplauncher.json") << Manifest();
    std::ofstream(dir / "one" / "infinity.json") << Profile("one", "One");
    const PackSet packs = ReadPackFolder(dir, &errors);
    CHECK(packs.Games().size() == 1);
    REQUIRE(errors.size() == 1);
    CHECK(errors.front().starts_with("two"));
}
