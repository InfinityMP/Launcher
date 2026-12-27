#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/online/GameRecords.h"
#include "core/online/PlayerProfiles.h"
#include "ui/pages/Cards.h"

using namespace infinity::core;
using namespace infinity::core::online;

namespace {

constexpr const char *kBoards = R"({"boards":[
  {"id":"kills","title":"Kills","columns":[{"title":"Kills"},{"title":"Deaths"}],"periods":["ever","month"]},
  {"id":"lap-canyon","title":"Canyon","group":"Best laps","columns":[{"title":"Time","unit":"ms"}],"periods":["ever"],"checked":false}]})";
constexpr const char *kCareer = R"({"name":"Cy D","places":[
  {"board":"kills","period":"ever","place":70,"of":431,"value":12,"also":[3]},
  {"board":"kills","period":"month","place":2,"of":9,"value":5,"also":[1]}],"facts":[{"title":"Matches","value":212}]})";

// A server that answers what it is given, by the address after its own; anything else is 404. Who asks may still do so
// when the test is over.
class FakeServer {
  public:
    RoomCommunity::Get Get() {
        return [its = its_](const std::string &url) {
            std::unique_lock lock(its->mutex);
            its->asked.push_back(url);
            its->changed.notify_all();
            for (const std::string &slow : its->slow)
                if (url.starts_with(slow)) its->changed.wait_for(lock, std::chrono::seconds(20), [&] { return its->open; });
            for (const auto &[path, answer] : its->says)
                if (url.ends_with(path)) return answer;
            return RoomCommunity::Answer{404, R"({"error":{"code":"NO"}})"};
        };
    }
    void Say(const std::string &path, int status, const std::string &body = "") {
        std::lock_guard lock(its_->mutex);
        its_->says[path] = {status, body};
    }
    // A server that takes its time, until the test is over.
    void Slow(const std::string &address) {
        std::lock_guard lock(its_->mutex);
        its_->slow.push_back(address);
    }
    std::vector<std::string> Asked() {
        std::lock_guard lock(its_->mutex);
        return its_->asked;
    }
    ~FakeServer() {
        std::lock_guard lock(its_->mutex);
        its_->open = true;
        its_->changed.notify_all();
    }

  private:
    struct Its {
        std::mutex mutex;
        std::condition_variable changed;
        std::map<std::string, RoomCommunity::Answer> says;
        std::vector<std::string> asked, slow;
        bool open = false;
    };
    std::shared_ptr<Its> its_ = std::make_shared<Its>();
};
// The community of before: a board of its own, and what it was asked for.
class Before final : public IGameCommunity {
  public:
    std::vector<std::string> scopes;
    CommunitySnapshot Snapshot(const std::string &game, const std::string &scope) override {
        if (scopes.empty() || scopes.back() != scope) scopes.push_back(scope);
        CommunitySnapshot s;
        s.loading = false;
        s.board.emplace();
        s.board->game = game, s.board->kind = "points";
        s.lobbies.emplace();
        return s;
    }
    TracksSnapshot Tracks(const std::string &) override { return {TracksSnapshot::State::Soon, {}}; }
};

CommunitySnapshot Until(IGameCommunity &community, const std::string &scope, const std::function<bool(const CommunitySnapshot &)> &done) {
    CommunitySnapshot s;
    for (int i = 0; i < 300; ++i) {
        s = community.Snapshot("testgame", scope);
        if (done(s)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return s;
}

GameRecords::Sources From(const std::string &address, const std::string &player = "Cy D") {
    return {[address](const std::string &) { return address; },
            [address] { return std::vector<std::pair<std::string, std::string>>{{"testgame", address}, {"nobody", ""}}; },
            [player](const std::string &) { return player; }};
}

} // namespace

TEST_CASE("records: a server's boards, and nothing in them trusted") {
    const auto boards = ParseOwnBoards(kBoards);
    REQUIRE(boards);
    REQUIRE(boards->size() == 2);
    CHECK((*boards)[0].id == "kills");
    REQUIRE((*boards)[0].columns.size() == 2);
    CHECK((*boards)[0].columns[1].title == "Deaths");
    CHECK((*boards)[0].checked);
    CHECK((*boards)[1].group == "Best laps");
    CHECK((*boards)[1].columns[0].time);
    CHECK_FALSE((*boards)[1].checked);

    const auto odd = ParseOwnBoards(R"({"boards":[
      {"id":"../admin","title":"Path","columns":[{"title":"A"}],"periods":["ever"]},
      {"id":"UP","title":"Upper case","periods":["ever"]},
      {"id":"a","title":"  Li\u0007ne ","columns":[{"title":"1"},{"title":"2"},{"title":"3"},{"title":"4"},{"title":"5"},{"title":"6"}],"periods":["decade","week","week"],"new":{"x":1}},
      {"id":"a","title":"The same again","periods":["ever"]},
      {"id":"b","periods":["ever"]},
      {"id":"c","title":"For a period of its own","periods":["decade"]},
      7, null]})");
    REQUIRE(odd);
    REQUIRE(odd->size() == 2);
    CHECK((*odd)[0].title == "Line");
    CHECK((*odd)[0].columns.size() == 5);
    CHECK((*odd)[0].periods == std::vector<std::string>{"week"});
    CHECK((*odd)[1].title == "b");
    CHECK((*odd)[1].columns.size() == 1);
    CHECK(ParseOwnBoards(R"({"boards":[]})")->empty());
    CHECK_FALSE(ParseOwnBoards("<html>"));
    CHECK_FALSE(ParseOwnBoards(R"({"error":{"code":"NOT_FOUND"}})"));
}

TEST_CASE("records: the lines of a board") {
    const auto boards = *ParseOwnBoards(kBoards);
    const auto lines = ParseOwnLines(R"({"lines":[
      {"place":1,"name":"Ann","value":9007199254740992,"also":[34,5,6],"note":"B+","at":1},
      {"place":1,"name":"","value":-3},
      {"place":0,"name":"No place","value":3},
      {"place":3,"name":"Bo","value":1e300,"also":"none"}],"total":431})", boards[0]);
    REQUIRE(lines);
    REQUIRE(lines->rows.size() == 3);
    CHECK(lines->total == 431);
    CHECK(lines->rows[0].value == 9007199254740992);
    CHECK(lines->rows[0].also == std::vector<int64_t>{34}); // one more column, so one more number
    CHECK(lines->rows[0].note == "B+");
    CHECK(lines->rows[1].name.empty()); // renamed since: the server does not know the new name yet
    CHECK(lines->rows[1].value == -3);
    CHECK(lines->rows[2].value == 9007199254740992);
    CHECK(lines->rows[2].also.empty());
    CHECK(ParseOwnLines(R"({"lines":[]})", boards[0])->rows.empty());
    CHECK(ParseOwnLines(R"({"lines":[{"place":1,"name":"A","value":1}],"total":-5})", boards[0])->total == 1);
    CHECK_FALSE(ParseOwnLines(R"({"error":{"code":"NO_BOARD"}})", boards[0]));
}

TEST_CASE("records: a player's career") {
    const auto boards = *ParseOwnBoards(kBoards);
    const auto career = ParseCareer(R"({"name":"Cy","places":[
      {"board":"kills","period":"month","place":2,"of":1,"value":5,"also":[1,2]},
      {"board":"gone","period":"ever","place":1,"of":1,"value":5},
      {"board":"kills","period":"decade","place":1,"of":1,"value":5}],
      "facts":[{"title":"Time played","value":5400000,"unit":"ms"},{"title":"Favourite map","text":"Harbour","group":"Maps"},{"title":"Nothing"},{"value":3}]})", boards);
    REQUIRE(career);
    REQUIRE(career->places.size() == 1);
    CHECK(career->places[0].title == "Kills");
    CHECK(career->places[0].of == 2); // never fewer than the place
    CHECK(career->places[0].also == std::vector<int64_t>{1});
    REQUIRE(career->facts.size() == 2);
    CHECK(career->facts[0].time);
    CHECK(career->facts[1].text == "Harbour");
    CHECK_FALSE(ParseCareer(R"({"error":{"code":"NO_PLAYER"}})", boards));
}

TEST_CASE("records: which board a scope asks for") {
    const auto boards = *ParseOwnBoards(kBoards);
    CHECK(ScopeOf(boards, "").scope == "kills/ever");
    CHECK(ScopeOf(boards, "kills/month").scope == "kills/month");
    CHECK(ScopeOf(boards, "lap-canyon/month").scope == "lap-canyon/ever"); // not kept for a month
    CHECK(ScopeOf(boards, "singles").scope == "kills/ever");               // another server's word
    CHECK(ScopeOf(boards, "lap-canyon/ever").board == 1);
}

TEST_CASE("records: a board's numbers in words") {
    using infinity::ui::cards::Amount;
    CHECK(Amount(1234567, false) == "1,234,567");
    CHECK(Amount(9007199254740992, false) == "9,007,199,254,740,992");
    CHECK(Amount(-3, false) == "-3");
    CHECK(Amount(83456, true) == "1:23.456");
    CHECK(Amount(5400000, true) == "1:30:00");
    CHECK(Amount(-1, true) == "0:00.000");
}

TEST_CASE("records: a game's own server is asked, and the community of before only for its lobbies") {
    FakeServer server;
    server.Say("/v1/boards", 200, kBoards);
    server.Say("/v1/boards/kills?period=ever&count=50", 200, R"({"lines":[{"place":1,"name":"Ann","value":9,"also":[1]}],"total":431})");
    server.Say("/v1/boards/kills?period=month&count=50", 200, R"({"lines":[],"total":0})");
    server.Say("/v1/players/Cy%20D", 200, kCareer);
    Before before;
    GameRecords records(From("https://r.example"), server.Get(), before);
    CommunitySnapshot s = Until(records, "", [](const CommunitySnapshot &c) { return c.board->Own() && c.board->me; });
    REQUIRE(s.board);
    REQUIRE(s.board->Own());
    CHECK(s.board->kind == "own");
    CHECK(s.board->scope == "kills/ever");
    CHECK(s.board->total == 431);
    REQUIRE(s.board->rows.size() == 1);
    CHECK(s.board->rows[0].value == 9);
    REQUIRE(s.board->me);
    CHECK(s.board->me->rank == 70);
    CHECK(s.board->me->name == "Cy D");
    CHECK(s.lobbies); // still from the others
    CHECK(before.scopes.back() == kNoBoard);
    CHECK(server.Asked() == std::vector<std::string>{"https://r.example/v1/boards", "https://r.example/v1/boards/kills?period=ever&count=50",
                                                     "https://r.example/v1/players/Cy%20D"});

    // another period: its head at once, its lines when they come; the career is known already
    s = records.Snapshot("testgame", "kills/month");
    CHECK(s.board->scope == "kills/month");
    CHECK(s.board->lines == Leaderboard::Lines::Coming);
    s = Until(records, "kills/month", [](const CommunitySnapshot &c) { return c.board->lines == Leaderboard::Lines::Here; });
    CHECK(s.board->lines == Leaderboard::Lines::Here);
    CHECK(s.board->rows.empty());
    CHECK(s.board->me->rank == 2);
    CHECK(server.Asked().size() == 4);
    // and back: kept, nothing asked
    CHECK(records.Snapshot("testgame", "kills/ever").board->rows.size() == 1);

    // one that does not come says so
    server.Say("/v1/boards/lap-canyon?period=ever&count=50", 503);
    s = Until(records, "lap-canyon/ever", [](const CommunitySnapshot &c) { return c.board->lines == Leaderboard::Lines::Away; });
    CHECK(s.board->lines == Leaderboard::Lines::Away);
    CHECK(s.board->title == "Canyon");
}

TEST_CASE("records: a server from before the standard, and one that is away, leave the game to the others") {
    for (const int status : {404, 503, 0}) {
        CAPTURE(status);
        FakeServer server;
        server.Say("/v1/boards", status);
        Before before;
        GameRecords records(From("https://old.example"), server.Get(), before);
        const CommunitySnapshot first = records.Snapshot("testgame", "kills/month"); // a word of another server's
        for (int i = 0; i < 300 && server.Asked().empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        const CommunitySnapshot s = records.Snapshot("testgame", "singles");
        using NoBoard = CommunitySnapshot::NoBoard;
        CHECK(first.no_board == NoBoard::Coming);
        CHECK(s.no_board == (status == 404 ? NoBoard::None : NoBoard::Away)); // no board is not no answer
        REQUIRE(s.board);
        CHECK(s.board->kind == "points");
        CHECK(first.board->kind == "points");
        CHECK(before.scopes == std::vector<std::string>{"", "singles"});
        CHECK(server.Asked() == std::vector<std::string>{"https://old.example/v1/boards"}); // not again at once, and no name told
    }
    Before before;
    FakeServer server;
    GameRecords nobody(From(""), server.Get(), before);
    CHECK(nobody.Snapshot("testgame", "").board->kind == "points");
    CHECK(server.Asked().empty());
}

TEST_CASE("records: a slow server holds up no other game, no profile for long, and not the end") {
    using Clock = std::chrono::steady_clock;
    FakeServer server;
    server.Say("/v1/boards", 200, kBoards);
    server.Say("/v1/players/Cy%20D", 200, kCareer);
    server.Slow("https://slow.example");
    Before before;
    auto records = std::make_unique<GameRecords>(
        GameRecords::Sources{[](const std::string &game) { return game == "testgame" ? "https://r.example" : "https://slow.example"; },
                             [] { return std::vector<std::pair<std::string, std::string>>{{"slowgame", "https://slow.example"}, {"testgame", "https://r.example"}}; },
                             [](const std::string &) { return std::string(); }},
        server.Get(), before);
    CHECK(records->Snapshot("slowgame", "").no_board == CommunitySnapshot::NoBoard::Coming);
    for (int i = 0; i < 300 && server.Asked().empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const CommunitySnapshot s = Until(*records, "", [](const CommunitySnapshot &c) { return c.board && c.board->Own(); });
    CHECK(s.board->Own());
    const auto began = Clock::now();
    const std::vector<GameStats> careers = records->Careers("Cy D");
    REQUIRE(careers.size() == 1); // the other's
    CHECK(careers[0].game == "testgame");
    CHECK(Clock::now() - began < std::chrono::seconds(6));
    const auto ends = Clock::now();
    records.reset();
    CHECK(Clock::now() - ends < std::chrono::seconds(1));
}

TEST_CASE("records: a server out of order keeps its boards, and says that they are old") {
    // a clock that the test sets, which those who ask may read when it is over
    const auto minutes = std::make_shared<std::atomic<int>>(0);
    const auto now = [minutes, start = GameRecords::Clock::now()] { return start + std::chrono::minutes(*minutes); };
    FakeServer server;
    server.Say("/v1/boards", 200, kBoards);
    server.Say("/v1/boards/kills?period=ever&count=50", 200, R"({"lines":[{"place":1,"name":"Ann","value":9}],"total":1})");
    Before before;
    GameRecords records(From("https://r.example", ""), server.Get(), before, now);
    CommunitySnapshot s = Until(records, "", [](const CommunitySnapshot &c) { return c.board->Own() && !c.board->rows.empty(); });
    REQUIRE(s.board->rows.size() == 1);
    CHECK_FALSE(s.board->old);
    // another period's lines do not come, and this one's stay as they were
    server.Say("/v1/boards/kills?period=month&count=50", 502);
    s = Until(records, "kills/month", [](const CommunitySnapshot &c) { return c.board->lines == Leaderboard::Lines::Away; });
    CHECK(s.board->lines == Leaderboard::Lines::Away);
    CHECK_FALSE(records.Snapshot("testgame", "kills/ever").board->old);
    for (const std::string &url : server.Asked()) CHECK(url.find("/v1/players/") == std::string::npos); // nobody to ask for

    // the page opens again while the server, or what stands before it, says something else
    const auto old = [](const CommunitySnapshot &c) { return c.board && c.board->old; };
    for (const int status : {0, 200, 401, 403, 429, 500, 503}) {
        CAPTURE(status);
        server.Say("/v1/boards", status, "<html>later</html>");
        *minutes += 6;
        s = Until(records, "kills/ever", old);
        REQUIRE(s.board);
        CHECK(s.board->old);
        CHECK(s.board->rows.size() == 1);
        server.Say("/v1/boards", 200, kBoards);
        *minutes += 2; // it is asked again soon
        s = Until(records, "kills/ever", [&](const CommunitySnapshot &c) { return !old(c); });
        CHECK_FALSE(s.board->old);
        CHECK(s.board->rows.size() == 1);
    }
    // it has none any more
    server.Say("/v1/boards", 404);
    *minutes += 6;
    s = Until(records, "kills/ever", [](const CommunitySnapshot &c) { return c.board && !c.board->Own(); });
    CHECK_FALSE(s.board->Own());
    CHECK(s.no_board == CommunitySnapshot::NoBoard::None);
    // and has them again: seen when the page opens a little later, not after ten minutes
    server.Say("/v1/boards", 200, kBoards);
    *minutes += 2;
    s = Until(records, "kills/ever", [](const CommunitySnapshot &c) { return c.board && c.board->Own(); });
    CHECK(s.board->Own());
}

TEST_CASE("records: what is no list of boards is none, from a server that never had any") {
    for (const int status : {200, 401, 403, 426}) {
        CAPTURE(status);
        FakeServer server;
        server.Say("/v1/boards", status, "<html>hello</html>");
        Before before;
        GameRecords records(From("https://old.example"), server.Get(), before);
        const CommunitySnapshot s = Until(records, "", [](const CommunitySnapshot &c) { return c.no_board != CommunitySnapshot::NoBoard::Coming; });
        CHECK(s.no_board == CommunitySnapshot::NoBoard::None);
        CHECK(s.board->kind == "points");
    }
}

TEST_CASE("records: a profile's careers come from the games' own servers") {
    FakeServer server;
    server.Say("/v1/boards", 200, kBoards);
    server.Say("/v1/players/Cy%20D", 200, kCareer);
    Before before;
    GameRecords records(From("https://r.example"), server.Get(), before);
    const std::vector<GameStats> careers = records.Careers("Cy D");
    REQUIRE(careers.size() == 1);
    CHECK(careers[0].game == "testgame");
    CHECK(careers[0].rank == 70);
    CHECK(careers[0].of == 431);
    REQUIRE(careers[0].career);
    CHECK(careers[0].career->places.size() == 2);
    CHECK(records.Careers("Nobody").empty());
    CHECK(records.Careers("").empty());
    CHECK(server.Asked().size() == 3); // the boards once
}

TEST_CASE("records: whose server is asked") {
    class Listed final : public IServerDirectory {
      public:
        std::vector<ServerListing> list;
        std::vector<ServerListing> Servers(const std::string &) override { return list; }
        std::optional<std::string> records; // not known
        std::optional<std::string> Records(const std::string &) override { return records; }
        uint64_t Revision() const override { return 0; }
    } servers;
    class Choice final : public IServerChoice {
      public:
        std::string chosen;
        std::string Chosen(const std::string &) const override { return chosen; }
        void Choose(const std::string &, const std::string &) override {}
        Known LastKnown(const std::string &) const override { return {}; }
        void Remember(const std::string &, const Known &) override {}
    } choice;
    class Online final : public games::IOnlineChoice {
      public:
        games::OnlineEndpoints For(const games::InfinityProfile &) override {
            games::OnlineEndpoints to;
            to.server = "https://plays.example/";
            return to;
        }
    } online;
    games::InfinityProfile game;
    game.id = "t", game.server_game = "testgame";
    CHECK(RecordsAddress(game, online, servers) == "https://plays.example");
    CHECK(CareerAddress(game, choice, servers).empty());
    ServerListing stranger;
    stranger.address = "http://203.0.113.9:7000", stranger.up = true;
    servers.list = {stranger};
    CHECK(CareerAddress(game, choice, servers).empty()); // nobody chose it
    ServerListing official = stranger;
    official.address = "https://official.example", official.official = true;
    servers.list = {stranger, official};
    CHECK(CareerAddress(game, choice, servers) == "https://official.example");
    choice.chosen = stranger.address;
    CHECK(CareerAddress(game, choice, servers) == stranger.address);
    game.rooms.emplace().records = "https://records.example/"; // its players keep its rooms
    CHECK(RecordsAddress(game, online, servers) == "https://records.example");
    CHECK(CareerAddress(game, choice, servers) == "https://records.example");
    servers.records = "https://listed.example"; // the Beholder's list has the last word
    CHECK(RecordsAddress(game, online, servers) == "https://listed.example");
    CHECK(CareerAddress(game, choice, servers) == "https://listed.example");
    servers.records = ""; // it has none: neither the file's nor a room's is asked
    CHECK((RecordsAddress(game, online, servers).empty() && CareerAddress(game, choice, servers).empty()));
    game.rooms.reset(); // a game with servers of its own to play on: theirs
    CHECK(RecordsAddress(game, online, servers) == "https://plays.example");
}
