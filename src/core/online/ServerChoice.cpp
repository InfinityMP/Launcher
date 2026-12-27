#include "core/online/ServerChoice.h"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <system_error>

#include "core/platform/Candidate.h"

namespace infinity::core::online {

const ServerListing *AutomaticServer(const std::vector<ServerListing> &servers) {
    const auto official = std::find_if(servers.begin(), servers.end(), [](const ServerListing &s) { return s.official && s.up; });
    if (official != servers.end()) return &*official;
    return servers.empty() ? nullptr : &servers.front();
}

IServerChoice::Known SettingsServerChoice::LastKnown(const std::string &game_id) const {
    const std::string kept = settings_.Get("server_last." + game_id);
    const size_t space = kept.find(' ');
    Known known{kept.substr(0, space), space == std::string::npos ? "" : kept.substr(space + 1)};
    // "<port> <address>": an older launcher may have remembered another server since
    const std::string lobby = settings_.Get("server_lobby." + game_id);
    int port = 0;
    const auto read = std::from_chars(lobby.data(), lobby.data() + lobby.size(), port);
    if (read.ec == std::errc() && port > 0 && port <= 65535 && !known.address.empty() && std::string_view(read.ptr, lobby.data() + lobby.size()) == " " + known.address)
        known.lobby_port = port;
    known.official = !known.address.empty() && settings_.Get("server_official." + game_id) == known.address;
    return known;
}

void SettingsServerChoice::Remember(const std::string &game_id, const Known &server) {
    if (LastKnown(game_id) == server) return;
    settings_.Set("server_last." + game_id, server.identity.empty() ? server.address : server.address + " " + server.identity);
    const std::string lobby = server.lobby_port ? std::to_string(server.lobby_port) + " " + server.address : std::string();
    if (settings_.Get("server_lobby." + game_id) != lobby) settings_.Set("server_lobby." + game_id, lobby);
    const std::string official = server.official ? server.address : std::string();
    if (settings_.Get("server_official." + game_id) != official) settings_.Set("server_official." + game_id, official);
}

games::OnlineEndpoints PlayerOnlineChoice::For(const games::InfinityProfile &game) {
    games::OnlineEndpoints to;
    to.player_identity = endpoints_.Identity();
    const std::vector<ServerListing> servers = game.server_game.empty() ? std::vector<ServerListing>{} : directory_.Servers(game.server_game);
    std::string chosen = choice_.Chosen(game.id);
    const IServerChoice::Known last = choice_.LastKnown(game.id);
    const ServerListing *listing = nullptr;
    if (!chosen.empty()) {
        const auto it = std::find_if(servers.begin(), servers.end(), [&](const ServerListing &s) { return s.address == chosen; });
        if (it != servers.end()) listing = &*it;
        // Infinity's own server, picked by hand, moved: the list has the new one, and an official server under another address
        // (one picked in a launcher that did not note whose it was is known by its domain)
        else if (((last.official && last.address == chosen) || OnInfinitysDomain(chosen)) && std::any_of(servers.begin(), servers.end(), [](const ServerListing &s) { return s.official && s.up; })) {
            choice_.Choose(game.id, "");
            chosen.clear();
        }
    }
    if (!chosen.empty()) to.server = chosen;
    else if ((listing = AutomaticServer(servers))) to.server = listing->address;
    if (to.server.empty()) to.server = last.address; // the directory has not answered: the last one it gave
    // the server's own accounts ("" in its listing) or its provider's; one not listed: as it was, else the launcher's
    if (listing) to.identity = listing->identity;
    else if (!to.server.empty()) to.identity = to.server == last.address ? last.identity : endpoints_.Identity();
    else if (platform::Candidate()) to.identity = endpoints_.Identity(); // left to itself, a mod signs in to the live network
    // the player's sign-in goes to such a server (OpenSmash.h): only to Infinity's own, or to the one they chose
    const int lobby = listing && (listing->official || !chosen.empty()) ? listing->lobby_port : 0;
    to.listed = listing != nullptr;
    to.lobby_port = listing ? lobby : to.server == last.address ? last.lobby_port : 0;
    if (listing) choice_.Remember(game.id, {listing->address, listing->identity, lobby, listing->official});
    if (const std::string beholder = endpoints_.Beholder(); !GamesKnowBeholder(beholder)) to.beholder = beholder;
    return to;
}

} // namespace infinity::core::online