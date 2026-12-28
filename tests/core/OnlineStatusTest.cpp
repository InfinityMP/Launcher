// The portal's public status, read into the network's games.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <map>
#include <string>
#include <thread>

#include "core/online/Endpoints.h"
#include "core/online/OnlineStatus.h"
#include "core/online/PortalApi.h"

using namespace infinity::core::online;

TEST_CASE("online: the portal's status gives each game's players and servers") {
    const auto games = ParseStatus(R"({"updated":1,"online":12,"games":[
        {"id":"mkwmp","title":"Mario Kart World","state":"up","players":7,
         "servers":[{"name":"Infinity Official","address":"mkwrecompmp.anarqz.dev","region":"sa-east","version":"2.0.13",
                     "official":true,"up":true,"players":4,"capacity":50,"queued":0},
                    {"name":"Community server","address":"192.0.2.1:7000","official":false,"up":true,"players":3,"capacity":10}]},
        {"id":"forzamp","state":"idle","players":0,"servers":[]},
        {"title":"no id: skipped"}]})");
    REQUIRE(games);
    CHECK(games->size() == 2);
    const GameOnline &mkw = games->at("mkwmp");
    CHECK(mkw.players == 7);
    CHECK(mkw.state == "up");
    REQUIRE(mkw.servers.size() == 2);
    CHECK(mkw.servers[0].official);
    CHECK(mkw.servers[0].capacity == 50);
    CHECK_FALSE(mkw.servers[1].official);
    CHECK(games->at("forzamp").servers.empty());
    CHECK_FALSE(ParseStatus("<html>Under attack</html>"));
    CHECK_FALSE(ParseStatus(R"({"games":"none"})"));
}
TEST_CASE("online: the counts come for a signed-in player; signed out there are none") {
    const auto wait = [](const PortalStatusPoller &p, bool known) {
        for (int i = 0; i < 200 && p.Snapshot().known != known; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return p.Snapshot();
    };
    const PortalStatusPoller in([] {
        return PortalResult<std::string>{200, "", R"({"games":[{"id":"mkwmp","state":"up","players":7,"servers":[]}]})"};
    });
    const OnlineSnapshot seen = wait(in, true);
    REQUIRE(seen.known);
    CHECK(seen.games.at("mkwmp").players == 7);

    std::atomic<int> asked = 0;
    const PortalStatusPoller out([&] { return ++asked, PortalResult<std::string>{0, std::string(kNotSignedIn), std::nullopt}; });
    while (asked == 0) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    CHECK_FALSE(out.Snapshot().known);
    CHECK(out.Snapshot().games.empty());
}

TEST_CASE("online: a service's address made an origin; official only on Infinity's own host") {
    CHECK(NormalizeServiceUrl("id.anarqz.dev") == "https://id.anarqz.dev");
    CHECK(NormalizeServiceUrl("  HTTPS://ID.Anarqz.dev/ ") == "https://id.anarqz.dev");
    CHECK(NormalizeServiceUrl("http://192.168.1.5:8080/identity/") == "http://192.168.1.5:8080/identity");
    CHECK(NormalizeServiceUrl("ftp://x").empty());
    CHECK(NormalizeServiceUrl("https://").empty());
    CHECK(NormalizeServiceUrl("a b").empty());
    CHECK(NormalizeServiceUrl("https://me@id.anarqz.dev").empty());
    CHECK(IsOfficialIdentity("https://id.anarqz.dev/"));
    CHECK_FALSE(IsOfficialIdentity("https://id.anarqz.dev.evil.example"));
    CHECK_FALSE(IsOfficialIdentity("http://id.anarqz.dev"));
    CHECK_FALSE(IsOfficialIdentity("https://id.anarqz.dev:8443"));
    CHECK(IsOfficialBeholder("beholder.anarqz.dev"));
    CHECK_FALSE(IsOfficialBeholder("https://id.anarqz.dev"));
}
TEST_CASE("portal: the launcher API's answers read") {
    const auto board = ParseLeaderboard(R"({"game":"mkwmp","title":"Mario Kart World","kind":"vr","at":1796083200,"page":1,"pages":9,"total":431,
        "rows":[{"rank":1,"name":"Zed","vr":12000,"races":340,"avatar":"https://cdn.discordapp.com/a.png"},{"rank":1,"name":"Yo","vr":12000,"races":null,"avatar":null}],
        "me":{"rank":12,"name":"Ana","vr":8450,"races":210,"avatar":null}})");
    REQUIRE(board);
    CHECK(board->rows.size() == 2);
    CHECK(board->rows[1].races == -1);
    CHECK(board->at == 1796083200);
    REQUIRE(board->me);
    CHECK(board->me->rank == 12);
    CHECK_FALSE(ParseLeaderboard(R"({"error":"No such game."})"));

    const auto lobbies = ParseLobbies(R"({"supported":true,"at":1796083200000,"players":{"online":9,"inLobbies":7,"searching":1},
        "lobbies":[{"kindName":"Race","stateName":"Racing","capacity":24,"taken":3,"course":{"id":1,"name":"Peach Beach"},
                    "players":[{"name":"Ana","avatar":null,"count":2},{"name":"Bo","platform":"switch"},{"name":"Cy","platform":"ps5"},
                               {"name":"Di","platform":"pc"},{"name":"Ed","platform":"toaster"},{"name":"Flo","platform":5}],"morePlayers":0}],"idle":[{"name":"Di","avatar":null,"count":1}]})");
    REQUIRE(lobbies);
    CHECK(lobbies->known);
    CHECK(lobbies->online == 9);
    REQUIRE(lobbies->lobbies.size() == 1);
    CHECK(lobbies->lobbies[0].course == "Peach Beach");
    REQUIRE(lobbies->lobbies[0].players.size() == 6);
    CHECK(lobbies->lobbies[0].players[0].count == 2);
    const char *consoles[] = {"", "switch", "ps5", "", "", ""}; // the PC, one not told and one not known are the same: no console
    for (size_t i = 0; i < 6; ++i) CHECK(lobbies->lobbies[0].players[i].console == consoles[i]);
    CHECK(lobbies->idle.size() == 1);

    const auto profile = ParseProfile(R"({"name":"Ana","avatarUrl":null,"relation":"owner","online":true,
        "playing":{"title":"Mario Kart World","inLobby":true,"stateName":"Racing","course":{"name":"Peach Beach"}},
        "stats":[{"game":"mkwmp","title":"Mario Kart World","rank":12,"of":431,"vr":8450,"races":210}],
        "ranked":[{"title":"Mario Tennis Fever","modes":[{"name":"Singles","current":{"grade":"B+","points":2100}},{"name":"Doubles","current":null}]}],
        "friends":[{"name":"Bo","avatarUrl":"https://cdn.discordapp.com/b.png"}]})");
    REQUIRE(profile);
    CHECK(profile->playing_course == "Peach Beach");
    CHECK(profile->stats[0].of == 431);
    REQUIRE(profile->ranked.size() == 1);
    CHECK(profile->friends_visible);
    CHECK(profile->friends[0].avatar == "https://cdn.discordapp.com/b.png");

    // {"exp":1796083800} as base64url
    CHECK(TokenExpiry("nplnid1.eyJleHAiOjE3OTYwODM4MDB9.sig") == 1796083800);
    CHECK(TokenExpiry("garbage") == 0);
}
namespace {
class KeptSettings final : public infinity::core::settings::ISettings {
  public:
    std::string Get(std::string_view key) const override {
        const auto it = values.find(std::string(key));
        return it == values.end() ? "" : it->second;
    }
    void Set(std::string_view key, const std::string &value) override { values[std::string(key)] = value; }
    std::map<std::string, std::string> values;
};
} // namespace

TEST_CASE("endpoints: Infinity's own at infinitymp.dev; its former anarqz.dev addresses kept in settings are read as it") {
    KeptSettings settings;
    CHECK(SettingsEndpoints(settings).Identity() == "https://id.infinitymp.dev");
    CHECK(SettingsEndpoints(settings).Beholder() == "https://beholder.infinitymp.dev");
    settings.values = {{"identity_url", "https://id.anarqz.dev"}, {"beholder_url", "beholder.anarqz.dev"}};
    CHECK(SettingsEndpoints(settings).Identity() == "https://id.infinitymp.dev");
    CHECK(SettingsEndpoints(settings).Beholder() == "https://beholder.infinitymp.dev");
    CHECK(IsOfficialIdentity("https://id.infinitymp.dev"));
    CHECK(IsOfficialBeholder("https://beholder.infinitymp.dev/"));
    SettingsEndpoints endpoints(settings);
    CHECK(endpoints.SetIdentity("https://id.anarqz.dev"));
    CHECK(settings.values["identity_url"].empty()); // Infinity's own: no address kept
    CHECK(endpoints.SetBeholder("https://community.example/beholder"));
    CHECK(settings.values["beholder_url"] == "https://community.example/beholder");
}