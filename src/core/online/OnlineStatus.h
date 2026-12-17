#pragma once

#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace infinity::core::online {

// A game server as the Beholder lists it (through the portal's status).
struct ServerListing {
    std::string name, address, region, version;
    std::string identity;  // the Identity Provider its accounts come from ("" its own accounts)
    bool official = false; // the Beholder holds its key among the official ones
    bool up = false;
    int players = 0, capacity = 0, queued = 0;
};

// A game on the network, by its network id (GameDescriptor's server_game: "mkwmp").
struct GameOnline {
    std::string id, title;
    std::string state; // up | idle | down | unknown
    int players = 0;   // playing now, on every server
    std::vector<ServerListing> servers;
};

struct OnlineSnapshot {
    bool known = false;  // an answer has come
    std::map<std::string, GameOnline, std::less<>> games;
    uint64_t revision = 0;
};

// The network's games: how many play each and on which servers. Every call returns at once.
class IOnlineStatus {
  public:
    virtual ~IOnlineStatus() = default;
    virtual OnlineSnapshot Snapshot() const = 0;
};

// The portal's public status (GET /api/status) read into games; nothing when it is not one.
std::optional<std::map<std::string, GameOnline, std::less<>>> ParseStatus(std::string_view json);

// Asks the portal for its status every 20 s on a thread of its own.
class PortalStatusPoller final : public IOnlineStatus {
  public:
    static constexpr std::string_view kPortal = "https://infinity.anarqz.dev";
    explicit PortalStatusPoller(std::string portal = std::string(kPortal));
    ~PortalStatusPoller() override;
    PortalStatusPoller(const PortalStatusPoller &) = delete;
    PortalStatusPoller &operator=(const PortalStatusPoller &) = delete;

    OnlineSnapshot Snapshot() const override;

  private:
    void Work();

    std::string url_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    OnlineSnapshot snapshot_;
    bool stop_ = false, failing_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online
