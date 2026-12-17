#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/online/PortalApi.h"

namespace infinity::core::online {

// What the portal says of a player, for the profile page.
struct ProfileSnapshot {
    enum class Problem { None, Offline, SignedOut, NotFound, Unavailable };
    std::optional<Profile> profile;  // the last one that came (kept when a later ask fails, unless the player is gone)
    bool loading = true;             // asked, and nothing came yet
    Problem problem = Problem::None; // the last ask's
    uint64_t revision = 0;
};

// Why a profile did not come, from the portal's answer (status 0: no answer).
ProfileSnapshot::Problem ProfileProblem(int status, const std::string &error);

class IPlayerProfiles {
  public:
    virtual ~IPlayerProfiles() = default;
    // A player's profile by gamertag, any case ("" the signed-in player's own), as last fetched; the first ask fetches it.
    virtual ProfileSnapshot Snapshot(const std::string &name) = 0;
    // Asks the portal again (a page opened on it, or the player asked), at most once every 10 seconds a player.
    virtual void Refresh(const std::string &name) = 0;
};

// A game the player has numbers in: its leaderboard place, its ranked modes, or both; in the profile's order.
struct GameNumbers {
    std::string game, title;                // the portal's id and name
    const GameStats *board = nullptr;       // into the profile
    const RankedGame *ranked = nullptr;
};
std::vector<GameNumbers> NumbersByGame(const Profile &p);

// The profiles from the portal's launcher API, on a worker of their own. Another player's profile is asked at most once
// every 3 seconds (the portal's limit for them); the player's own goes first.
class PortalProfiles final : public IPlayerProfiles {
  public:
    explicit PortalProfiles(IPortalApi &api);
    ~PortalProfiles() override;
    PortalProfiles(const PortalProfiles &) = delete;
    PortalProfiles &operator=(const PortalProfiles &) = delete;

    ProfileSnapshot Snapshot(const std::string &name) override;
    void Refresh(const std::string &name) override;

  private:
    using Clock = std::chrono::steady_clock;
    struct Entry {
        ProfileSnapshot snap;
        bool due = true;
        Clock::time_point fetched_at{}, retry_at{};
    };
    Entry &Find(const std::string &name); // under the lock: made (and due) the first time
    void Work();

    IPortalApi &api_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::string, Entry> players_; // by the gamertag in lower case
    Clock::time_point other_at_{};         // the last ask for another player's profile
    bool kick_ = false, stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online
