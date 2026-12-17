#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/InstallInspector.h"
#include "core/games/Library.h"
#include "core/games/RecompLauncherLibrary.h"

namespace infinity::core::games {

// A game on Home: what the launcher remembers, and what its folder holds now.
struct LibraryGame {
    LibraryEntry entry;
    InstallFacts facts;
    bool ReadyToPlay() const { return facts.game && facts.installed && facts.accepted && facts.set_up && !ModNeedsInstall(facts); }
};

// A game Recomp Launcher installed that Infinity supports and does not list yet.
struct FoundInstall {
    const GameDescriptor *game = nullptr;
    RecompLauncherEntry entry;
    InstallFacts facts;
};

// The player's games: Infinity's own list, checked against the folders, and what Recomp Launcher has.
class GameLibrary {
  public:
    GameLibrary(const IGameCatalog &catalog, ILibraryStore &store, std::filesystem::path recomplauncher_dir);

    // Reads the list and looks at every folder again.
    void Refresh();
    const std::vector<LibraryGame> &Games() const { return games_; }
    const LibraryGame *Find(std::string_view game_id) const;
    // Recomp Launcher's installs of supported games the list has from another folder (read only from its library.json;
    // one of a game the list does not have yet is added to it by Refresh).
    const std::vector<FoundInstall> &Found() const { return found_; }
    // The games Refresh added from Recomp Launcher since this was last asked.
    std::vector<std::string> TakeAdopted();

    // Adds a folder (replacing the game's earlier entry: one install per game) and saves the list.
    bool Add(LibraryEntry entry);
    bool Remove(std::string_view game_id); // only from the list: the folder stays
    // Remembers a change to an entry (its copy, its runner).
    bool Update(const LibraryEntry &entry);

    // Where Infinity installs a game when the player has no preference: a short path, as Recomp Launcher's library
    // (recomps limit their path length): C:\Infinity Library\<id>, ~/Games/Infinity Library/<id>.
    static std::filesystem::path DefaultInstallDir(std::string_view game_id);

    const IGameCatalog &Catalog() const { return catalog_; }

  private:
    const IGameCatalog &catalog_;
    ILibraryStore &store_;
    std::filesystem::path recomplauncher_dir_;
    std::vector<LibraryEntry> entries_;
    std::vector<LibraryGame> games_;
    std::vector<FoundInstall> found_;
    std::vector<std::string> adopted_;
};

} // namespace infinity::core::games
