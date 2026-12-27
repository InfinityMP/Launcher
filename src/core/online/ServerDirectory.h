#pragma once

#include <condition_variable>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/online/Endpoints.h"
#include "core/online/OnlineStatus.h"

namespace infinity::core::online {

// Each game's servers, as the Beholder in use lists them (the player picks one per game).
class IServerDirectory {
  public:
    virtual ~IServerDirectory() = default;
    // The last list for the network's game id ("mkwmp"); empty until it came. Asking makes it be kept up to date.
    virtual std::vector<ServerListing> Servers(const std::string &game) = 0;
    // The server that keeps the leaderboards and careers of a game whose players open its rooms themselves, as that list
    // names it: "" it has none; nullopt not known (the list did not come yet, or does not say).
    virtual std::optional<std::string> Records(const std::string & /*game*/) { return std::nullopt; }
    virtual uint64_t Revision() const = 0;
};

// GET <beholder>/v2/<game>/listings: {"items": [{endpoint, name, official, identity, region, version, players,
// capacity, meta: {queued, lobbyPort}}]}. Only http(s)://host[:port] endpoints are kept. Pure.
std::vector<ServerListing> ParseListings(std::string_view json);
// The same answer's "records", "https://host[:port]"; "" the game has none; nullopt it is not there, or no such address. Pure.
std::optional<std::string> ParseRecordsServer(std::string_view json);

// The Beholder asked on a thread of its own, every two minutes for the games asked about.
class BeholderDirectory final : public IServerDirectory {
  public:
    explicit BeholderDirectory(const IEndpoints &endpoints);
    ~BeholderDirectory() override;
    BeholderDirectory(const BeholderDirectory &) = delete;
    BeholderDirectory &operator=(const BeholderDirectory &) = delete;

    std::vector<ServerListing> Servers(const std::string &game) override;
    std::optional<std::string> Records(const std::string &game) override;
    uint64_t Revision() const override;

  private:
    void Work();

    const IEndpoints &endpoints_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::set<std::string> wanted_;
    std::map<std::string, std::vector<ServerListing>> lists_;
    std::map<std::string, std::string> records_;
    uint64_t revision_ = 0;
    bool stop_ = false, news_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online