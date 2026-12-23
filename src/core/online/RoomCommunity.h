#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "core/online/GameCommunity.h"

namespace infinity::core::online {

// A game whose lobbies are its players' own rooms: they are in the Beholder's list, and the month's points come from
// the game's own records server (InfinityProfile::rooms).

// GET <beholder>/v2/<game>/listings read into lobbies: {"items": [{name, players, capacity, version, meta: {code,
// racing}}]}. Anybody may announce a room, so nothing in it is trusted: one without a sound code is left out, names
// are cleaned and cut. A game on the Infinity SDK: its rooms say a key and whether they are hidden (meta: {key, r0..}; a
// hidden one is left out, only its code opens it), and its servers ("kind": "server") an endpoint; code is then the place
// (IsPlace) and state "", which says nothing. Pure.
std::optional<Lobbies> ParseRooms(std::string_view json);
// A room's code as it may be given to a game: letters, digits and dashes, 32 at most. Pure.
bool RoomCode(std::string_view code);

// GET <records>/v1/boards/month read into a leaderboard of points: {"lines": [{place, name, value}]}. month: "2026-12".
// Pure.
std::optional<Leaderboard> ParseMonthBoard(std::string_view json, const std::string &game, const std::string &month);
// GET <records>/v1/players/<name>: the player's own row of that board; nullopt with no points this month. Pure.
std::optional<BoardRow> ParseMonthPlace(std::string_view json);

class RoomCommunity final : public IGameCommunity {
  public:
    struct Answer {
        int status = 0; // 0: no answer
        std::string body;
    };
    using Get = std::function<Answer(const std::string &url)>; // blocking
    struct Sources {
        std::function<std::string()> beholder; // the one in use
        std::function<std::string()> player;   // the signed-in gamertag ("" none)
        std::map<std::string, std::string> records; // each game's records server, by network id ("" or none: no board)
    };
    RoomCommunity(Sources sources, Get get);
    ~RoomCommunity() override;
    RoomCommunity(const RoomCommunity &) = delete;
    RoomCommunity &operator=(const RoomCommunity &) = delete;

    CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") override;
    TracksSnapshot Tracks(const std::string &) override { return {TracksSnapshot::State::Soon, {}}; }

  private:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        CommunitySnapshot snap;
        bool board = true; // its month's points are asked for too
        Clock::time_point asked{}, rooms_due{}, board_due{};
    };
    void Work();
    void FetchRooms(const std::string &game);
    void FetchBoard(const std::string &game);
    void Done(const std::string &game, const std::function<void(Entry &)> &change);

    const Sources sources_;
    const Get get_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::string, Entry> games_;
    bool stop_ = false, news_ = false;
    std::thread worker_;
};

// Each game's own source, by its network id; the others' is the network's.
class CommunityByGame final : public IGameCommunity {
  public:
    explicit CommunityByGame(IGameCommunity &network) : network_(network) {}
    void Use(const std::string &game, IGameCommunity &source) { own_[game] = &source; }
    CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") override { return Of(game).Snapshot(game, scope); }
    TracksSnapshot Tracks(const std::string &game) override { return Of(game).Tracks(game); }

  private:
    IGameCommunity &Of(const std::string &game) {
        const auto it = own_.find(game);
        return it == own_.end() ? network_ : *it->second;
    }
    IGameCommunity &network_;
    std::map<std::string, IGameCommunity *> own_;
};

// The Get of the launcher itself: HTTPS (http:// for an address that says so), 1 MB at most. patience: how many seconds the
// server may take to be reached and for each piece of its answer (0: as long as a download may).
RoomCommunity::Answer HttpAnswer(const std::string &url, int patience = 0);

} // namespace infinity::core::online
