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
    bool ReadyToPlay() const { return facts.game && facts.installed && facts.accepted && facts.set_up && !entry.rebuild && !ModNeedsInstall(facts); }
};

// A game Recomp Launcher installed that Infinity supports and does not list yet.
struct FoundInstall {
    const GameDescriptor *game = nullptr;
    RecompLauncherEntry entry;
    InstallFacts facts;
    bool taken_off = false; // the player took it off Home (or uninstalled it from Infinity): offered again, never added by itself
};

// The player's games: Infinity's own list, checked against the folders, and what Recomp Launcher has.
class GameLibrary {
  public:
    GameLibrary(const IGameCatalog &catalog, ILibraryStore &store, std::filesystem::path recomplauncher_dir);

    // Reads the list and looks at every folder again.
    void Refresh();
    const std::vector<LibraryGame> &Games() const { return games_; }
    const LibraryGame *Find(std::string_view game_id) const;
    // Every entry on the list, those of games the launcher does not have now too.
    const std::vector<LibraryEntry> &Entries() const { return entries_; }
    // Recomp Launcher's installs of supported games the list has from another folder, or that the player took off Home
    // (read only from its library.json; one of a game the list does not have yet is added to it by Refresh).
    const std::vector<FoundInstall> &Found() const { return found_; }
    // The games Refresh added from Recomp Launcher since this was last asked.
    std::vector<std::string> TakeAdopted();

    // Adds a folder (replacing the game's earlier entry: one install per game) and saves the list.
    bool Add(LibraryEntry entry);
    bool Remove(std::string_view game_id); // only from the list: the folder stays, and what LibraryEntry::gone says
    // Takes the game off Home and keeps its entry, hidden: its folder (Recomp Launcher's) is not listed again by itself.
    bool Hide(std::string_view game_id);
    // Remembers a change to an entry (its copy, its runner).
    bool Update(const LibraryEntry &entry);
    // The app the game is played with from now on (LiveLibrary.h describes the game with it the next time it is composed).
    bool PlayWith(std::string_view game_id, const std::string &app);
    // The entry's folder is Recomp Launcher's own: adopted from it, or a folder its library.json names.
    bool FromRecompLauncher(const LibraryEntry &entry) const;
    const std::filesystem::path &RecompLauncherDir() const { return recomplauncher_dir_; }

    // Where Infinity installs a game when the player has no preference: a short path, as Recomp Launcher's library
    // (recomps limit their path length): C:\Infinity Library\<id>, ~/Games/Infinity Library/<id>.
    static std::filesystem::path DefaultInstallDir(std::string_view game_id); // <LibraryRoot()>/<game_id>
    // The library's folder, where new games go: the one library.json names, else
    //   Windows "%SystemDrive%\Infinity Library", Linux "~/Games/Infinity Library".
    static std::filesystem::path LibraryRoot();
    static std::filesystem::path DefaultLibraryRoot();
    static void UseLibraryRoot(const std::filesystem::path &folder); // "": the default
    // The library's folder from now on, kept in library.json.
    bool SetFolder(const std::filesystem::path &folder);

    const IGameCatalog &Catalog() const { return catalog_; }

  private:
    bool Save(); // the entries, and those of removed games
    void Recall(LibraryEntry &entry) const; // the approved mod an earlier entry of the game had

    const IGameCatalog &catalog_;
    ILibraryStore &store_;
    std::filesystem::path recomplauncher_dir_;
    std::vector<LibraryEntry> entries_;
    std::vector<LibraryEntry> gone_; // LibraryEntry::gone: one for each game
    GameApps apps_;
    bool switched_ = false; // PlayWith said another than the games are described with: nothing is learnt from them until they are anew
    std::vector<LibraryGame> games_;
    std::vector<FoundInstall> found_;
    std::vector<std::string> adopted_;
    std::vector<std::filesystem::path> recomplauncher_paths_; // every install Recomp Launcher's library.json names
};

} // namespace infinity::core::games
