#pragma once

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "core/online/PortalApi.h"

namespace infinity::core::online {

// What the portal shows of one game: its leaderboard's first page (with the player's own row) and its live lobbies.
struct CommunitySnapshot {
    std::optional<Leaderboard> board;
    enum class NoBoard { None, Coming, Away } no_board = NoBoard::None; // why there is no board: Away, its server did not answer
    std::optional<Lobbies> lobbies;
    bool no_lobbies = false; // the portal lists no lobbies for this game (404): not an outage
    bool loading = true;   // nothing came yet
    std::string error;     // the last failure's words ("" none)
    uint64_t revision = 0;
};

// The best times on a game's tracks, as last fetched.
struct TracksSnapshot {
    enum class State { Loading, Ready, Soon, Offline } state = State::Loading; // Soon: the portal has none for this game yet
    TrackBoard board; // Ready (kept through a later failure)
};

// The scope that asks for a game's lobbies alone: its leaderboard comes from its own server (GameRecords.h).
inline constexpr std::string_view kNoBoard = "-";

class IGameCommunity {
  public:
    virtual ~IGameCommunity() = default;
    // The game's last data by its network id ("mkwmp"); asking keeps it fresh while it is asked for (lobbies every 20 s;
    // the board, which changes at most hourly, once as the page opens), and lets it rest after.
    // scope: the board asked for (a ranked game's mode; "" the game's first). Another one is fetched at once; until it
    // comes the board is the one before (its scope says which).
    virtual CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") = 0;
    // The game's track records, fetched as the page that asks opens (they change at most hourly).
    virtual TracksSnapshot Tracks(const std::string &game) = 0;
};

class PortalCommunity final : public IGameCommunity {
  public:
    explicit PortalCommunity(IPortalApi &api);
    ~PortalCommunity() override;
    PortalCommunity(const PortalCommunity &) = delete;
    PortalCommunity &operator=(const PortalCommunity &) = delete;

    CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") override;
    TracksSnapshot Tracks(const std::string &game) override;

  private:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        CommunitySnapshot snap;
        std::string scope; // the board asked for
        Clock::time_point asked{}, board_at{}, lobbies_at{}; // board_at: not fetched again before it (after a failure)
        bool board_done = false, lobbies_done = false;
    };
    struct TracksEntry {
        TracksSnapshot snap;
        Clock::time_point asked{}, due{}; // due: when it is fetched next
    };
    void Work();
    void FetchTracks(const std::string &game);

    IPortalApi &api_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::string, Entry> games_;
    std::map<std::string, TracksEntry> tracks_;
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online