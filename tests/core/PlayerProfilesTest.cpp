// A player's profile from the portal: its answer read, its games' numbers put together, and the worker that asks.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>

#include "core/online/PlayerProfiles.h"
#include "core/online/PlayerReports.h"

using namespace infinity::core::online;

namespace {

// The launcher API's example profile (portal/docs/launcher-api.md), with a VR game, a ranked one and a friend.
constexpr const char *kAna = R"({
  "name": "Ana", "avatarUrl": "https://cdn.discordapp.com/avatars/123/abc.png?size=64", "relation": "friend", "online": true,
  "playing": { "game": "mkwmp", "title": "Mario Kart World", "inLobby": true, "kind": "race", "kindName": "Race",
               "state": "racing", "stateName": "Racing", "course": { "id": 226602232, "name": "Peach Beach" } },
  "stats": [ { "game": "mkwmp", "title": "Mario Kart World", "rank": 12, "of": 431, "vr": 8450, "races": 210, "page": 1 },
             { "game": "deluxekartmp", "title": "Mario Kart 8 Deluxe", "rank": 3, "of": 90, "vr": 9100, "races": null, "page": 1 } ],
  "ranked": [ { "game": "mtfrecompmp", "title": "Mario Tennis Fever", "modes": [
      { "mode": "singles", "name": "Singles", "rackets": "No Fever Rackets", "doubles": false,
        "current": { "season": 323, "month": "2026-12", "points": 2100, "grade": "B+", "progress": 0.26,
                     "rank": 7, "of": 40, "wins": 5, "losses": 2, "quits": 0 },
        "history": [ { "season": 322, "month": "2026-11", "points": 2000, "grade": "B", "progress": 0.5,
                       "rank": 9, "of": 33, "wins": 3, "losses": 3, "quits": 1 } ] },
      { "mode": "doubles-fever", "name": "Doubles", "rackets": "Fever Rackets", "doubles": true, "current": null,
        "history": [ { "season": 321, "month": "2026-10", "points": 3000, "grade": "S+", "progress": null,
                       "rank": 1, "of": 12, "wins": 9, "losses": 0, "quits": 0 } ] } ] } ],
  "friendsVisibility": "members",
  "friends": [ { "name": "Bo", "avatarUrl": "https://cdn.discordapp.com/embed/avatars/3.png" },
               { "name": "Cy", "avatarUrl": null, "state": "playing", "game": "mkwmp", "gameName": "Mario Kart World" } ]
})";

class FakePortal final : public IPortalApi {
  public:
    PortalResult<Leaderboard> Board(const std::string &, const std::string &, int) override { return {}; }
    PortalResult<Lobbies> LiveLobbies(const std::string &) override { return {}; }
    PortalResult<Profile> PlayerProfile(const std::string &name) override {
        ++calls;
        PortalResult<Profile> r;
        if (name.empty()) r.status = 200, r.value = ParseProfile(kAna);
        else r.status = 404, r.error = "No player has this gamertag.";
        return r;
    }
    PortalResult<bool> ReportPlayer(const std::string &name, ReportReason reason) override {
        PortalResult<bool> r;
        if (name == "Cheater" && reason == ReportReason::Cheating) r.status = 201, r.value = true;
        else r.status = 429, r.error = "TOO_MANY_REPORTS";
        return r;
    }
    std::atomic<int> calls{0};
};

bool Eventually(const std::function<bool()> &done) {
    for (int i = 0; i < 300 && !done(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return done();
}

} // namespace

TEST_CASE("profile: the portal's answer read whole: where they play, VR places, ranked months, friends") {
    const auto p = ParseProfile(kAna);
    REQUIRE(p);
    CHECK(p->relation == "friend");
    CHECK(p->playing_game == "mkwmp");
    CHECK(p->in_lobby);
    CHECK(p->playing_state == "Racing");
    CHECK(p->playing_course == "Peach Beach");
    REQUIRE(p->stats.size() == 2);
    CHECK(p->stats[0].rank == 12);
    CHECK(p->stats[0].page == 1);
    CHECK(p->stats[1].races == -1); // MK8 counts no races
    REQUIRE(p->ranked.size() == 1);
    const RankedGame &mtf = p->ranked[0];
    CHECK(mtf.game == "mtfrecompmp");
    REQUIRE(mtf.modes.size() == 2);
    REQUIRE(mtf.modes[0].current);
    CHECK(mtf.modes[0].current->grade == "B+");
    CHECK(mtf.modes[0].current->points == 2100);
    CHECK(mtf.modes[0].current->rank == 7);
    CHECK(mtf.modes[0].current->of == 40);
    CHECK(mtf.modes[0].current->wins == 5);
    CHECK(mtf.modes[0].current->progress == doctest::Approx(0.26));
    CHECK(mtf.modes[0].history.size() == 1);
    CHECK(mtf.modes[0].history[0].month == "2026-11");
    CHECK_FALSE(mtf.modes[1].current); // not ranked this month
    CHECK(mtf.modes[1].doubles);
    CHECK(mtf.modes[1].history[0].progress < 0); // S+: no next grade
    CHECK(p->friends_visible);
    REQUIRE(p->friends.size() == 2);
    CHECK(p->friends[0].state.empty()); // only the player's own list says what a friend does
    CHECK(p->friends[1].game_name == "Mario Kart World");

    const auto hidden = ParseProfile(R"({"name":"Zed","avatarUrl":null,"relation":"member","online":false,"playing":null,
        "stats":[],"ranked":[],"friendsVisibility":"me","friends":null})");
    REQUIRE(hidden);
    CHECK_FALSE(hidden->friends_visible);
    CHECK(hidden->playing_title.empty());
    CHECK_FALSE(ParseProfile(R"({"error":"No player has this gamertag."})"));
}

TEST_CASE("profile: a game's numbers together, VR games first, in the profile's order") {
    const auto p = ParseProfile(kAna);
    REQUIRE(p);
    const auto games = NumbersByGame(*p);
    REQUIRE(games.size() == 3);
    CHECK(games[0].game == "mkwmp");
    CHECK(games[0].board == &p->stats[0]);
    CHECK_FALSE(games[0].ranked);
    CHECK(games[2].game == "mtfrecompmp");
    CHECK(games[2].ranked == &p->ranked[0]);
    CHECK_FALSE(games[2].board);
}

TEST_CASE("profile: why one did not come") {
    using P = ProfileSnapshot::Problem;
    CHECK(ProfileProblem(0, "NOT_SIGNED_IN") == P::SignedOut);
    CHECK(ProfileProblem(401, "") == P::SignedOut);
    CHECK(ProfileProblem(0, "") == P::Offline);
    CHECK(ProfileProblem(404, "No player has this gamertag.") == P::NotFound);
    CHECK(ProfileProblem(503, "Profiles aren't answering right now.") == P::Unavailable);
    CHECK(ProfileProblem(200, "") == P::Unavailable); // an answer that could not be read
}

TEST_CASE("profile: the worker fetches each player once, by gamertag in any case") {
    FakePortal api;
    PortalProfiles profiles(api);
    CHECK(profiles.Snapshot("").loading);
    REQUIRE(Eventually([&] { return !profiles.Snapshot("").loading; }));
    const ProfileSnapshot mine = profiles.Snapshot("");
    REQUIRE(mine.profile);
    CHECK(mine.profile->name == "Ana");
    CHECK(mine.problem == ProfileSnapshot::Problem::None);

    profiles.Snapshot("Nobody");
    REQUIRE(Eventually([&] { return !profiles.Snapshot("NOBODY").loading; }));
    CHECK(profiles.Snapshot("nobody").problem == ProfileSnapshot::Problem::NotFound);
    CHECK_FALSE(profiles.Snapshot("nobody").profile);
    profiles.Refresh("Nobody"); // asked a moment ago: not again yet
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(api.calls == 2);
}

TEST_CASE("report: the portal's body names the player and the reason, as text") {
    CHECK(ReportBody("Ana", ReportReason::OffensiveName) == R"({"name":"Ana","reason":"offensive-name"})");
    CHECK(ReportBody("a\"b\\c", ReportReason::Other) == R"({"name":"a\"b\\c","reason":"other"})");
    CHECK(ReportReasonId(ReportReason::Cheating) == "cheating");
    CHECK(ReportReasonId(ReportReason::Harassment) == "harassment");
}

TEST_CASE("report: each ticket's outcome, once, after the portal answered") {
    FakePortal api;
    PortalReports reports(api);
    const uint64_t filed = reports.File("Cheater", ReportReason::Cheating);
    const uint64_t refused = reports.File("Ana", ReportReason::Other);
    CHECK(filed != refused);
    std::optional<ReportOutcome> a, b;
    REQUIRE(Eventually([&] {
        if (!a) a = reports.Take(filed);
        if (!b) b = reports.Take(refused);
        return a && b;
    }));
    CHECK(a->filed);
    CHECK(a->status == 201);
    CHECK_FALSE(b->filed);
    CHECK(b->status == 429);
    CHECK(b->error == "TOO_MANY_REPORTS");
    CHECK_FALSE(reports.Take(filed)); // given once
}
