#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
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

// Who keeps the records of a game whose rooms its players keep: the server the Beholder's list names for it. The one its
// infinity.json names counts only while the list does not say. "" the list says it has none; nullopt nobody names one.
std::optional<std::string> RoomRecords(const games::InfinityProfile &game, IServerDirectory &servers);
// Who keeps a game's records: that server, else the one it plays on. "" nobody.
std::string RecordsAddress(const games::InfinityProfile &game, games::IOnlineChoice &online, IServerDirectory &servers);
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
//
// Anybody may run such a server, so none can hold anything up: each is asked on a thread of its own that nobody waits for,
// not another game's page, not a profile for long, not the end of the program.
class GameRecords final : public IGameCommunity, public ICareers {
  public:
    struct Sources {
        std::function<std::string(const std::string &game)> address; // RecordsAddress, by the game's network id
        std::function<std::vector<std::pair<std::string, std::string>>()> careers; // each game's id and CareerAddress
        // whose own place that game's server is asked for: the signed-in gamertag, "" nobody's (no player, or a server that
        // is not to know them)
        std::function<std::string(const std::string &game)> player;
    };
    using Clock = std::chrono::steady_clock;
    // get is called from many threads, and may still be when this is gone: it holds what it needs. So does now (tests).
    GameRecords(Sources sources, RoomCommunity::Get get, IGameCommunity &others, std::function<Clock::time_point()> now = Clock::now);
    ~GameRecords() override;
    GameRecords(const GameRecords &) = delete;
    GameRecords &operator=(const GameRecords &) = delete;

    CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") override;
    TracksSnapshot Tracks(const std::string &game) override { return others_.Tracks(game); }
    // Waits three seconds at most. What comes later is there the next time.
    std::vector<GameStats> Careers(const std::string &name) override;

  private:
    struct Server;
    struct State; // shared with those who ask, and gone with the last of them
    std::optional<Leaderboard> Own(const std::string &address, const std::string &game, const std::string &scope, CommunitySnapshot::NoBoard *none,
                                   uint64_t *revision);
    static void Tend(State &state, const std::string &address);
    static std::shared_ptr<const std::vector<OwnBoard>> AskBoards(State &state, const std::string &address);
    static void AskCareer(State &state, const std::string &address, const std::string &name, const std::vector<OwnBoard> &boards);
    static std::optional<Career> CareerAt(State &state, const std::string &address, const std::string &name);

    const Sources sources_;
    IGameCommunity &others_;
    const std::shared_ptr<State> state_;
};
} // namespace infinity::core::online
