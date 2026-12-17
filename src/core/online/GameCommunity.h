#pragma once

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/online/PortalApi.h"

namespace infinity::core::online {

// What the portal shows of one game: its leaderboard's first page (with the player's own row) and its live lobbies.
struct CommunitySnapshot {
    std::optional<Leaderboard> board;
    std::optional<Lobbies> lobbies;
    bool loading = true;   // nothing came yet
    std::string error;     // the last failure's words ("" none)
    uint64_t revision = 0;
};

class IGameCommunity {
  public:
    virtual ~IGameCommunity() = default;
    // The game's last data by its network id ("mkwmp"); asking keeps it fresh (lobbies every 20 s, the board every
    // 5 minutes) while it is asked for, and lets it rest after.
    // scope: the board asked for (a ranked game's mode; "" the game's first). Another one is fetched at once; until it
    // comes the board is the one before (its scope says which).
    virtual CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") = 0;
};

class PortalCommunity final : public IGameCommunity {
  public:
    explicit PortalCommunity(IPortalApi &api);
    ~PortalCommunity() override;
    PortalCommunity(const PortalCommunity &) = delete;
    PortalCommunity &operator=(const PortalCommunity &) = delete;

    CommunitySnapshot Snapshot(const std::string &game, const std::string &scope = "") override;

  private:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        CommunitySnapshot snap;
        std::string scope; // the board asked for
        Clock::time_point asked{}, board_at{}, lobbies_at{};
        bool board_done = false, lobbies_done = false;
    };
    void Work();

    IPortalApi &api_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::string, Entry> games_;
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online