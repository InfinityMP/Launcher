#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "core/identity/Session.h"
#include "core/online/GameRecords.h"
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

// Where a profile comes from: blocking, any thread. status 0 with an error when there was no answer.
class IProfileSource {
  public:
    virtual ~IProfileSource() = default;
    virtual PortalResult<Profile> PlayerProfile(const std::string &name) = 0; // "" the signed-in player's own
};

// The social part of profiles from the Identity Provider in use (/identity/v1/players, behind the player's sign-in):
// name, avatar, relation, presence (to friends only) and the friends list. No game numbers: those are not social.
class IdentityProfileSource final : public IProfileSource {
  public:
    explicit IdentityProfileSource(identity::IPlayers &players) : players_(players) {}
    PortalResult<Profile> PlayerProfile(const std::string &name) override;
    static Profile FromCard(const identity::PlayerCard &card); // pure

  private:
    identity::IPlayers &players_;
};

// A profile's social part from one source, with the player's game numbers (leaderboard places, ranked months) from the
// portal, their times in the games with track records (the portal's ids), and their careers from the games' own servers,
// which count more than the portal's word. The social part decides: without it there is no profile; without the numbers
// the profile still comes, with none.
class ProfileWithNumbers final : public IProfileSource {
  public:
    ProfileWithNumbers(IProfileSource &social, IPortalApi &portal, std::vector<std::string> track_games = {}, ICareers *careers = nullptr)
        : social_(social), portal_(portal), track_games_(std::move(track_games)), careers_(careers) {}
    PortalResult<Profile> PlayerProfile(const std::string &name) override;

  private:
    void AddTracks(Profile &p, const std::string &name);
    void AddCareers(Profile &p, const std::string &name);
    IProfileSource &social_;
    IPortalApi &portal_;
    std::vector<std::string> track_games_;
    ICareers *careers_;
};

// The profiles kept for the profile page, asked on a worker of their own. Another player's profile is asked at most
// once every 3 seconds (the provider's limit for them: 20 a minute); the player's own goes first.
class ProfileCache final : public IPlayerProfiles {
  public:
    explicit ProfileCache(IProfileSource &source);
    ~ProfileCache() override;
    ProfileCache(const ProfileCache &) = delete;
    ProfileCache &operator=(const ProfileCache &) = delete;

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

    IProfileSource &source_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::string, Entry> players_; // by the gamertag in lower case
    Clock::time_point other_at_{};         // the last ask for another player's profile
    bool kick_ = false, stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online
