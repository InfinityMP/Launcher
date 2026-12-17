#include "core/online/ServerChoice.h"

#include <algorithm>

namespace infinity::core::online {

const ServerListing *AutomaticServer(const std::vector<ServerListing> &servers) {
    const auto official = std::find_if(servers.begin(), servers.end(), [](const ServerListing &s) { return s.official && s.up; });
    if (official != servers.end()) return &*official;
    return servers.empty() ? nullptr : &servers.front();
}

games::OnlineEndpoints PlayerOnlineChoice::For(const games::InfinityProfile &game) {
    games::OnlineEndpoints to;
    const std::vector<ServerListing> servers = game.server_game.empty() ? std::vector<ServerListing>{} : directory_.Servers(game.server_game);
    const std::string chosen = choice_.Chosen(game.id);
    const ServerListing *listing = nullptr;
    if (!chosen.empty()) {
        to.server = chosen;
        const auto it = std::find_if(servers.begin(), servers.end(), [&](const ServerListing &s) { return s.address == chosen; });
        if (it != servers.end()) listing = &*it;
    } else if ((listing = AutomaticServer(servers))) {
        to.server = listing->address;
    }
    // the server's own accounts ("" in its listing) or its provider's; one not listed: the launcher's
    if (!to.server.empty()) to.identity = listing ? listing->identity : endpoints_.Identity();
    if (const std::string beholder = endpoints_.Beholder(); !IsOfficialBeholder(beholder)) to.beholder = beholder;
    return to;
}

} // namespace infinity::core::online