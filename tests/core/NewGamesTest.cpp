#include <doctest/doctest.h>

#include <map>
#include <string>

#include "core/games/GameDescriptor.h"
#include "core/games/NewGames.h"

using namespace infinity::core::games;

namespace {

class MemorySettings final : public infinity::core::settings::ISettings {
  public:
    std::string Get(std::string_view key) const override {
        const auto it = values.find(std::string(key));
        return it == values.end() ? "" : it->second;
    }
    void Set(std::string_view key, const std::string &value) override { values[std::string(key)] = value; }
    std::map<std::string, std::string> values;
};

using Ids = std::vector<std::string>;
constexpr int64_t kNow = 1'766'188'800, kDay = 24 * 3600;

} // namespace

TEST_CASE("new games: the first start's games are all known") {
    MemorySettings settings;
    const NewGames first(settings, {"mkw", "starfox"}, kNow);
    CHECK(first.ToAnnounce().empty());
    CHECK_FALSE(first.IsNew("mkw"));
    CHECK(settings.values["games_known"] == "mkw,starfox");
    CHECK(NewGames(settings, {"mkw", "starfox"}, kNow + kDay).ToAnnounce().empty());
}

TEST_CASE("new games: one that came later is announced once, in the library's order, and stays new for two weeks") {
    MemorySettings settings;
    NewGames(settings, {"mkw"}, kNow);
    {
        NewGames games(settings, {"ssbu", "mkw", "prime"}, kNow);
        CHECK(games.ToAnnounce() == Ids{"ssbu", "prime"});
        CHECK(games.IsNew("ssbu"));
        CHECK_FALSE(games.IsNew("mkw"));
        games.Announced("ssbu");
        games.Announced("mkw"); // known already: nothing to say
        CHECK(games.ToAnnounce() == Ids{"prime"});
        CHECK(games.IsNew("ssbu"));
    }
    { // closed before the other was answered: it is announced again, the first is not
        const NewGames games(settings, {"ssbu", "mkw", "prime"}, kNow + 13 * kDay);
        CHECK(games.ToAnnounce() == Ids{"prime"});
        CHECK(games.IsNew("ssbu"));
    }
    const NewGames later(settings, {"ssbu", "mkw", "prime"}, kNow + 14 * kDay);
    CHECK_FALSE(later.IsNew("ssbu"));
    CHECK(later.IsNew("prime"));
}

TEST_CASE("new games: a community mod's game is new, and has no page of its own") {
    MemorySettings settings;
    NewGames(settings, {"mkw"}, kNow);
    const NewGames games(settings, {"mkw", "court", "prime"}, kNow, {"mkw", "court"});
    CHECK(games.ToAnnounce() == Ids{"prime"});
    CHECK((games.IsNew("court") && !games.IsNew("mkw")));
    // nor later, whoever has it then; and it is not new for ever
    CHECK(NewGames(settings, {"mkw", "court", "prime"}, kNow + kDay).ToAnnounce() == Ids{"prime"});
    CHECK_FALSE(NewGames(settings, {"mkw", "court"}, kNow + 14 * kDay, {"court"}).IsNew("court"));
    // the first start's are all known, those too
    MemorySettings fresh;
    CHECK_FALSE(NewGames(fresh, {"mkw", "court"}, kNow, {"court"}).IsNew("court"));
}

TEST_CASE("new games: a game that left the library and came back is not new") {
    MemorySettings settings;
    NewGames(settings, {"mkw", "mk8"}, kNow);
    NewGames(settings, {"mkw"}, kNow);
    CHECK(NewGames(settings, {"mkw", "mk8"}, kNow).ToAnnounce().empty());
}

TEST_CASE("new games: whose project a game is, for its announcement") {
    const auto credit = [](const char *json) {
        const auto profile = ParseInfinityProfile(json, nullptr);
        REQUIRE(profile);
        return CreditOf(*profile);
    };
    // Infinity's own build of another's project: theirs
    const Credit fork = credit(R"({"id":"a","name":"A","channel":"fork","repo":"InfinityMP/A","known_repos":["someone/a"]})");
    CHECK(fork.authors == "someone");
    CHECK(fork.repo == "someone/a");
    const Credit official = credit(R"({"id":"a","name":"A","channel":"official","repo":"owner/a","known_repos":["old/a"]})");
    CHECK(official.authors == "owner");
    CHECK(official.repo == "owner/a");
    const Credit named = credit(R"({"id":"a","name":"A","repo":"team-org/a","credits":"The A Team","about":"A."})");
    CHECK(named.authors == "The A Team");
    CHECK(named.repo == "team-org/a");
}
