#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "core/games/PlayPreparation.h"
#include "core/online/GameCommunity.h"
#include "core/online/RoomCommunity.h"
#include "core/online/ServerChoice.h"

namespace infinity::core::online {

// The leaderboards and careers a game's own server keeps, asked in the one way every game on the Infinity SDK answers
// (docs/records.md there): which boards there are, the lines of one, a player's career. Anybody may run such a server, so
// nothing it says is trusted: ids are checked, words cleaned and cut, and what is not known is left out.

// GET <address>/v1/boards. nullopt: not such an answer. Pure.
std::optional<std::vector<OwnBoard>> ParseOwnBoards(std::string_view json);

// GET <address>/v1/boards/<id>. A line without a name is of a player whose new one the server does not know yet.
struct BoardLines {
    std::vector<BoardRow> rows;
    int total = 0;
};
std::optional<BoardLines> ParseOwnLines(std::string_view json, const OwnBoard &board); // pure

// GET <address>/v1/players/<gamertag>: the places on the boards given, and the facts. Pure.
std::optional<Career> ParseCareer(std::string_view json, const std::vector<OwnBoard> &boards);

// The board and the period a scope ("<id>/<period>") asks for; the first of each where there is no such one. Pure.
struct OwnScope {
    size_t board = 0;
    std::string period, scope;
};
OwnScope ScopeOf(const std::vector<OwnBoard> &boards, std::string_view scope); // boards: at least one

// Who keeps a game's records: the server its library entry names (a game whose rooms its players keep), else the server
// it plays on. "" nobody.
std::string RecordsAddress(const games::InfinityProfile &game, games::IOnlineChoice &online);
// The same for the players' profiles, which ask every game's: only an official server or one the player chose, so that no
// stranger's server is told whose profile is looked at.
std::string CareerAddress(const games::InfinityProfile &game, const IServerChoice &choice, IServerDirectory &servers);

// Players' careers on the games' own servers.
class ICareers {
  public:
    virtual ~ICareers() = default;
    // A player's in every game whose server keeps them. Blocking, from any thread.
    virtual std::vector<GameStats> Careers(const std::string &name) = 0;
};

// Each game's leaderboards from its own server. A server that has none (404, those from before the SDK) leaves the game to
// the community given, and so does one that never answered. What came last is kept while a server is away.
class GameRecords final : public IGameCommunity, public ICareers {
  public:
    struct Sources {
        std::function<std::string(const std::string &game)> address; // RecordsAddress, by the game's network id
        std::function<std::vector<std::pair<std::string, std::string>>()> careers; // each game's id and CareerAddress
        std::function<std::string()> player; // the signed-in gamertag ("" none)
    };
    GameRecords(Sources sources, RoomCommunity::Get get, IGameCommunity &others);
    ~GameRecords() override;
    GameRecords(const GameRecords &) = delete;
    GameRecords &operator=(const GameRecords &) = delete;

    CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") override;
    TracksSnapshot Tracks(const std::string &game) override { return others_.Tracks(game); }
    std::vector<GameStats> Careers(const std::string &name) override;

  private:
    using Clock = std::chrono::steady_clock;
    using Boards = std::shared_ptr<const std::vector<OwnBoard>>;
    struct Lines {
        BoardLines last;
        bool here = false, away = false; // away: the last ask failed
        Clock::time_point at{}, due{};
    };
    struct Server {
        Boards boards;     // null: it has none, or never answered
        bool away = false; // the last ask for them failed
        std::string scope; // the board shown
        std::map<std::string, Lines> lines; // by scope
        std::string player;                 // whose career it is
        std::optional<Career> career;
        Clock::time_point asked{}, boards_at{}, boards_due{}, career_at{}, career_due{};
        uint64_t revision = 0;
    };
    void Work();
    void Tend(const std::string &address);
    Boards AskBoards(const std::string &address);
    std::optional<Career> CareerAt(const std::string &address, const std::string &name);
    std::optional<Leaderboard> Own(const std::string &address, const std::string &game, const std::string &scope, CommunitySnapshot::NoBoard *none, uint64_t *revision);

    const Sources sources_;
    const RoomCommunity::Get get_;
    IGameCommunity &others_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::string, Server> servers_; // by address
    bool stop_ = false, news_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online
