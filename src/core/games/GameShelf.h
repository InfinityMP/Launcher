#pragma once

#include <string_view>
#include <vector>

#include "core/games/GameLibrary.h"

namespace infinity::core::games {

// Where a game stands for Add a game.
enum class ShelfState {
    FromRecompLauncher, // Recomp Launcher has it installed, and Infinity has not set it up: off Home, or on it to set up
    NotInstalled,       // neither launcher has it
    Installed,          // on Home
};

// One card of Add a game: the game, where it stands, and what each launcher has of it.
struct ShelfItem {
    const GameDescriptor *game = nullptr;
    ShelfState state = ShelfState::NotInstalled;
    const LibraryGame *listed = nullptr;  // its entry on Home (null: not there)
    const FoundInstall *found = nullptr;  // Recomp Launcher's install Infinity could use (null: none)
};

// Every game of the catalog whose name has the search in it (any letter case; empty: all), in the order Add a game
// shows them: Recomp Launcher's installs Infinity has not set up first, then the games not installed, then the installed
// ones; the catalog's order within each. The items point into games and found.
std::vector<ShelfItem> ArrangeShelf(const IGameCatalog &catalog, const std::vector<LibraryGame> &games,
                                    const std::vector<FoundInstall> &found, std::string_view search = {});

// Whether text has search in it, any ASCII letter case.
bool NameMatches(std::string_view text, std::string_view search);

} // namespace infinity::core::games
