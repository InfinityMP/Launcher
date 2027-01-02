#pragma once

#include <filesystem>
#include <set>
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
    // Its setup has to run though what an earlier one left is there: that may be of an older version, which crashes. One that
    // needs no files of the player's also runs once for a package that no setup is known to have gone through with.
    bool SetupDue() const {
        const auto &prepare = facts.Manifest().prepare;
        return entry.rebuild || (prepare && prepare->keeps_copy && !entry.package_sha256.empty() && entry.built != entry.package_sha256);
    }
    bool ReadyToPlay() const { return facts.game && facts.installed && facts.accepted && facts.set_up && !facts.wants_files && !SetupDue() && !ModNeedsInstall(facts); }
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
    // The other installs of games on it (LibraryEntry::aside).
    const std::vector<LibraryEntry> &Aside() const { return aside_; }
    // Recomp Launcher's installs of supported games the list has from another folder, or that the player took off Home
    // (read only from its library.json; one of a game the list does not have yet is added to it by Refresh).
    const std::vector<FoundInstall> &Found() const { return found_; }
    // The games Refresh added from Recomp Launcher since this was last asked.
    std::vector<std::string> TakeAdopted();

    // Adds a folder (replacing the game's earlier entry: one install per game) and saves the list.
    bool Add(LibraryEntry entry);
    // Only from the list: the folder stays, and what LibraryEntry::gone says. Another install of the game takes its place.
    bool Remove(std::string_view game_id);
    // Takes the game off Home and keeps its entry, hidden: its folder (Recomp Launcher's) is not listed again by itself.
    bool Hide(std::string_view game_id);
    // Remembers a change to an entry (its copy, its runner).
    bool Update(const LibraryEntry &entry);
    // The app the game is played with from now on (LiveLibrary.h describes the game with it the next time it is composed).
    bool PlayWith(std::string_view game_id, const std::string &app);
    // Whether the player agreed to that community mod as that developer's, and that they did (false: it cannot be saved).
    bool Agreed(std::string_view app, std::string_view developer) const;
    bool Agree(const std::string &app, const std::string &developer);
    // The same, with another install of the game: next is its entry from now on, and the one there now goes aside, last played with
    // now_app (forgotten when keep is false).
    bool Exchange(LibraryEntry next, const std::string &app, const std::string &now_app, bool keep);
    bool UpdateAside(const std::filesystem::path &install, const LibraryEntry &entry); // the one aside that is in that folder
    // The game ("": any) is to be described with another app than it is now: it is in no list until the library is put together
    // again. One of the player's own that was removed: it is to go from there.
    bool Switched(std::string_view game_id) const { return game_id.empty() ? !switched_.empty() : switched_.contains(game_id); }
    // The entry's folder is Recomp Launcher's own: adopted from it, or a folder its library.json names.
    bool FromRecompLauncher(const LibraryEntry &entry) const;
    const std::filesystem::path &RecompLauncherDir() const { return recomplauncher_dir_; }

    // Where Infinity installs a game when the player has no preference: a short path, as Recomp Launcher's library
    // (recomps limit their path length): C:\Infinity Library\<id>, ~/Games/Infinity Library/<id>.
    static std::filesystem::path DefaultInstallDir(std::string_view game_id); // <LibraryRoot()>/<game_id>
    // The same for a game as it is described now: a folder that no other install of the list has. beside: nor the one the game has.
    std::filesystem::path NewInstallDir(const GameDescriptor &game, bool beside = false) const;
    // The library's folder, where new games go: the one library.json names, else
    //   Windows "%SystemDrive%\Infinity Library", Linux "~/Games/Infinity Library" (a release candidate's: "Infinity Library Preview").
    static std::filesystem::path LibraryRoot();
    static std::filesystem::path DefaultLibraryRoot();
    static void UseLibraryRoot(const std::filesystem::path &folder); // "": the default
    // The library's folder from now on, kept in library.json.
    bool SetFolder(const std::filesystem::path &folder);

    const IGameCatalog &Catalog() const { return catalog_; }

  private:
    bool Save(); // the entries, those aside, and those of removed games
    void Recall(LibraryEntry &entry) const; // the approved mods the game's other entries, and earlier ones, had
    void BringBack(std::string_view game_id); // another install of a game whose entry went

    const IGameCatalog &catalog_;
    ILibraryStore &store_;
    std::filesystem::path recomplauncher_dir_;
    std::vector<LibraryEntry> entries_;
    std::vector<LibraryEntry> aside_; // LibraryEntry::aside
    std::vector<LibraryEntry> gone_; // LibraryEntry::gone: one for each game
    GameApps apps_;
    AgreedApps agreed_;
    std::set<std::string, std::less<>> switched_; // the games to be described with another app than they are: nothing is learnt from them until then
    std::vector<LibraryGame> games_;
    std::vector<FoundInstall> found_;
    std::vector<std::string> adopted_;
    std::vector<std::filesystem::path> recomplauncher_paths_; // every install Recomp Launcher's library.json names
};

} // namespace infinity::core::games
