// A game's track records: the portal's answers read, a portal that has none told from one that cannot be reached, and
// a player's own times.
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/online/GameCommunity.h"
#include "core/online/PlayerProfiles.h"

using namespace infinity::core::online;

namespace {

constexpr const char *kTracks = R"({"game":"mkwmp","board":"tracks","at":1797688000,"tracks":[
    {"course":2242582622,"name":"Mario Bros. Circuit","msec":87998,"holder":{"name":"Ana","avatar":"https://cdn.discordapp.com/a.png"}},
    {"course":7,"name":"Crown City","msec":null,"holder":null}]})";

class FakePortal final : public IPortalApi {
  public:
    PortalResult<Leaderboard> Board(const std::string &, const std::string &, int) override { return {404, "", std::nullopt}; }
    PortalResult<TrackBoard> Tracks(const std::string &) override {
        ++calls;
        std::lock_guard lock(mutex);
        return answer;
    }
    PortalResult<Lobbies> LiveLobbies(const std::string &) override { return {404, "", std::nullopt}; }
    PortalResult<Profile> PlayerProfile(const std::string &) override { return {}; }
    PortalResult<GameStats> PlayerGame(const std::string &, const std::string &) override { return {}; }
    PortalResult<bool> ReportPlayer(const std::string &, ReportReason) override { return {}; }
    void Answer(PortalResult<TrackBoard> r) {
        std::lock_guard lock(mutex);
        answer = std::move(r);
    }
    std::mutex mutex;
    PortalResult<TrackBoard> answer;
    std::atomic<int> calls{0};
};

TracksSnapshot::State Settled(PortalCommunity &community) {
    for (int i = 0; i < 400; ++i) {
        const auto s = community.Tracks("mkwmp").state;
        if (s != TracksSnapshot::State::Loading) return s;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return TracksSnapshot::State::Loading;
}

} // namespace

TEST_CASE("track records: every track in the game's order, one with no record empty") {
    const auto board = ParseTrackBoard(kTracks);
    REQUIRE(board);
    REQUIRE(board->tracks.size() == 2);
    CHECK(board->at == 1797688000);
    CHECK(board->tracks[0].course == 2242582622u); // past a signed 32-bit number
    CHECK(board->tracks[0].msec == 87998);
    CHECK(board->tracks[0].holder == "Ana");
    CHECK(board->tracks[0].avatar == "https://cdn.discordapp.com/a.png");
    CHECK(board->tracks[1].name == "Crown City");
    CHECK(board->tracks[1].msec == 0);
    CHECK(board->tracks[1].holder.empty());
    // a portal without them answers the VR board to the same address: none yet, not an empty board
    CHECK_FALSE(ParseTrackBoard(R"({"game":"mkwmp","kind":"vr","rows":[{"rank":1,"name":"Ana","vr":9000}]})"));
    CHECK_FALSE(ParseTrackBoard("oops"));
}

TEST_CASE("track records: fetched once as the page opens, not again while it stays open (they change hourly)") {
    FakePortal portal;
    portal.Answer({200, "", ParseTrackBoard(kTracks)});
    PortalCommunity community(portal);
    REQUIRE(Settled(community) == TracksSnapshot::State::Ready);
    for (int i = 0; i < 25; ++i) { // the page, open for a while
        community.Tracks("mkwmp");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(portal.calls == 1);
    CHECK(community.Tracks("mkwmp").board.at == 1797688000);
}

TEST_CASE("game community: a portal that lists no lobbies for the game is not an outage") {
    FakePortal portal; // its board and lobbies answer 404
    PortalCommunity community(portal);
    CommunitySnapshot s;
    for (int i = 0; i < 400 && (s = community.Snapshot("opensmashmp")).loading; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE_FALSE(s.loading);
    CHECK_FALSE(s.lobbies);
    CHECK(s.no_lobbies);
    CHECK(s.error.empty());
}

TEST_CASE("player cards: a fighting game's mastery, overall and per fighter; a player its server never saw is an empty card") {
    const auto card = ParsePlayerGame(R"({"game":"opensmashmp","name":"Ana","avatar":null,"at":1797871234567,
        "mastery":{"points":120,"games":9,"wins":6,"place":3,"of":40,"fighters":[
            {"fighter":"mario","fighterName":"Mario","points":100,"games":7,"wins":5,"place":1,"of":12},
            {"fighter":"fox","points":20,"games":2,"wins":1,"place":4,"of":9}]}})");
    REQUIRE(card);
    REQUIRE(card->mastery);
    CHECK_FALSE(card->tracks);
    CHECK(card->game == "opensmashmp");
    CHECK(card->rank == 3); // its place by mastery points
    CHECK(card->of == 40);
    CHECK(card->at == 1797871234); // milliseconds read as seconds
    CHECK(card->mastery->points == 120);
    CHECK(card->mastery->wins == 6);
    REQUIRE(card->mastery->fighters.size() == 2);
    CHECK(card->mastery->fighters[0].name == "Mario");
    CHECK(card->mastery->fighters[0].place == 1);
    CHECK(card->mastery->fighters[1].fighter == "fox");
    CHECK(card->mastery->fighters[1].name.empty()); // not given: the id stands for it

    const auto unseen = ParsePlayerGame(R"({"game":"opensmashmp","name":"Bo","avatar":null,"at":null,"mastery":null})");
    REQUIRE(unseen);
    REQUIRE(unseen->mastery);
    CHECK(unseen->mastery->fighters.empty());
    CHECK(unseen->rank == 0);
}

TEST_CASE("player cards: a profile gets a fighting game's card when the player has mastery points") {
    class Social final : public IProfileSource {
      public:
        PortalResult<Profile> PlayerProfile(const std::string &) override {
            Profile p;
            p.name = "Ana";
            return {200, "", p};
        }
    };
    class Portal final : public IPortalApi {
      public:
        PortalResult<Leaderboard> Board(const std::string &, const std::string &, int) override { return {}; }
        PortalResult<TrackBoard> Tracks(const std::string &) override { return {}; }
        PortalResult<Lobbies> LiveLobbies(const std::string &) override { return {}; }
        PortalResult<Profile> PlayerProfile(const std::string &) override { return {200, "", Profile{}}; }
        PortalResult<GameStats> PlayerGame(const std::string &game, const std::string &) override {
            if (game == "opensmashmp")
                return {200, "", ParsePlayerGame(R"({"game":"opensmashmp","at":1,"mastery":{"points":5,"games":1,"wins":1,"place":2,"of":3,"fighters":[]}})")};
            return {200, "", ParsePlayerGame(R"({"game":"quiet","at":1,"mastery":null})")};
        }
        PortalResult<bool> ReportPlayer(const std::string &, ReportReason) override { return {}; }
    };
    Social social;
    Portal portal;
    ProfileWithNumbers numbers(social, portal, {"opensmashmp", "quiet"});
    const auto p = numbers.PlayerProfile("Ana");
    REQUIRE(p.value);
    REQUIRE(p.value->stats.size() == 1); // "quiet": no points, no card
    CHECK(p.value->stats[0].game == "opensmashmp");
    REQUIRE(p.value->stats[0].mastery);
    CHECK(p.value->stats[0].rank == 2);
}

TEST_CASE("track records: a time reads as the game shows it") {
    CHECK(RaceTime(87998) == "1:27.998");
    CHECK(RaceTime(60000) == "1:00.000");
    CHECK(RaceTime(59007) == "0:59.007");
    CHECK(RaceTime(754030) == "12:34.030");
}

TEST_CASE("track records: a player's in a game, the fastest first, with their place or without one") {
    const auto ana = ParsePlayerGame(R"({"game":"mkwmp","name":"Ana","avatar":null,
        "stats":{"game":"mkwmp","title":"Mario Kart World","rank":12,"of":431,"vr":7421,"races":310,"page":1},"tracks":[
            {"course":1,"name":"Long","msec":150000,"rank":4},{"course":2,"name":"Short","msec":61500},{"course":3,"name":"Never","msec":null}]})");
    REQUIRE(ana);
    CHECK(ana->rank == 12);
    REQUIRE(ana->tracks);
    const auto tracks = FastestFirst(*ana->tracks);
    REQUIRE(tracks.size() == 2);
    CHECK(tracks[0].name == "Short");
    CHECK(tracks[0].rank == 0);
    CHECK(tracks[1].rank == 4);

    const auto new_one = ParsePlayerGame(R"({"game":"mkwmp","name":"Bo","avatar":null,"stats":null,"tracks":[]})");
    REQUIRE(new_one);
    CHECK(new_one->game == "mkwmp");
    CHECK(new_one->rank == 0);
    CHECK(new_one->tracks->empty());
    CHECK_FALSE(ParsePlayerGame(R"({"error":"No player has this gamertag."})"));
}

TEST_CASE("track records: a player's times go with their profile's numbers") {
    class Social final : public IProfileSource {
      public:
        PortalResult<Profile> PlayerProfile(const std::string &) override {
            Profile p;
            p.name = "Ana";
            return {200, "", p};
        }
    } social;
    class Portal final : public IPortalApi {
      public:
        PortalResult<Leaderboard> Board(const std::string &, const std::string &, int) override { return {}; }
        PortalResult<TrackBoard> Tracks(const std::string &) override { return {}; }
        PortalResult<Lobbies> LiveLobbies(const std::string &) override { return {}; }
        PortalResult<bool> ReportPlayer(const std::string &, ReportReason) override { return {}; }
        PortalResult<Profile> PlayerProfile(const std::string &) override {
            Profile p;
            p.name = "Ana";
            if (placed) p.stats.push_back({"mkwmp", "Mario Kart World", 12, 431, 7421, 310, std::nullopt, 1, 0, std::nullopt});
            return {200, "", p};
        }
        PortalResult<GameStats> PlayerGame(const std::string &game, const std::string &name) override {
            asked += game + "/" + name + " ";
            return answer;
        }
        bool placed = true;
        std::string asked;
        PortalResult<GameStats> answer;
    } portal;
    GameStats times;
    times.game = "mkwmp";
    times.tracks = std::vector<TrackRecord>(1);
    ProfileWithNumbers source(social, portal, {"mkwmp"});

    portal.answer = {200, "", times};
    auto p = source.PlayerProfile("").value;
    REQUIRE(p);
    CHECK(portal.asked == "mkwmp/Ana ");
    REQUIRE(p->stats.size() == 1);
    CHECK(p->stats[0].rank == 12); // the place stays the profile's
    REQUIRE(p->stats[0].tracks);
    CHECK(p->stats[0].tracks->size() == 1);

    portal.placed = false; // times, but no place: still a game of theirs
    p = source.PlayerProfile("").value;
    REQUIRE(p->stats.size() == 1);
    CHECK(p->stats[0].tracks);

    times.tracks->clear(); // neither
    portal.answer = {200, "", times};
    CHECK(source.PlayerProfile("").value->stats.empty());

    portal.placed = true, portal.answer = {503, "", std::nullopt}; // they did not come: not the same as none
    CHECK_FALSE(source.PlayerProfile("").value->stats.at(0).tracks);
}
TEST_CASE("track records: not there yet, out of reach and there are told apart") {
    using State = TracksSnapshot::State;
    FakePortal portal;
    State expected = State::Loading;
    SUBCASE("the portal answers without them") { portal.Answer({200, "", std::nullopt}), expected = State::Soon; }
    SUBCASE("the portal does not know the address") { portal.Answer({404, "", std::nullopt}), expected = State::Soon; }
    SUBCASE("no answer") { portal.Answer({0, "", std::nullopt}), expected = State::Offline; }
    SUBCASE("there") { portal.Answer({200, "", ParseTrackBoard(kTracks)}), expected = State::Ready; }
    PortalCommunity community(portal);
    CHECK(Settled(community) == expected);
    CHECK(community.Tracks("mkwmp").board.tracks.size() == (expected == State::Ready ? 2 : 0));
    CHECK(portal.calls == 1); // kept, not asked again each frame
}

TEST_CASE("track records: Mario Kart World has a board of them, by its own data file") {
    const infinity::core::games::BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    for (const auto &game : catalog.All()) CHECK(game.infinity.track_records == (game.Id() == "mkw"));
}
