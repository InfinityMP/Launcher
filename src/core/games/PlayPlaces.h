#pragma once

// Where an installed game can play besides Infinity's servers, as its infinity.json says ("other_servers"): the places the Servers
// tab has as cards, and going to one, which is a choice of the game's own setting, in its own file.

#include <string>
#include <vector>

#include "core/games/InstallInspector.h"

namespace infinity::core::games {

struct PlayPlace {
    OtherServers::Server server;
    bool on = false; // the game's settings have it there
};

// Those this version of the game has a choice for; none on: it plays on Infinity's servers.
std::vector<PlayPlace> PlacesOf(const InstallFacts &facts);
// value: a place's ("": back to Infinity's). false with error set when the game has no such choice, or its file cannot be written.
bool PlayAt(const InstallFacts &facts, const std::string &value, std::string *error);

} // namespace infinity::core::games
