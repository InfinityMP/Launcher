#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/games/GameLibrary.h"

namespace infinity::core::games {

// What uninstalling a game takes away besides its install, as the player chooses. Nothing extra by default.
struct UninstallChoices {
    bool copy = false;                   // the copy of the game the setup was given
    bool saves = false;                  // the recomp's saves
    bool recomplauncher_install = false; // the install itself, when it is Recomp Launcher's (else it is only forgotten)
};

// What uninstalling a game would do, for the player to choose from. Each extra comes with why it cannot be taken ("" it
// can).
struct UninstallPreview {
    std::string blocker;                       // "playing", "setting-up": nothing can be uninstalled now
    std::filesystem::path install;
    bool recomplauncher = false;               // the install is Recomp Launcher's own (Infinity uses it where it is)
    std::filesystem::path copy;                // the copy the setup was given ("" not known)
    bool copy_on_network = false;              // on another computer (a network share)
    std::string copy_blocker;                  // "unknown", "missing", "unsafe"
    std::vector<std::filesystem::path> saves;  // the saves there are now
    std::string saves_blocker;                 // "unknown" (the recomp names no place), "none" (none there), "unsafe"
};

// The paths an uninstall touches, and nothing else.
struct UninstallPlan {
    std::filesystem::path install;            // its contents go, then the folder when nothing is kept ("" not touched)
    std::vector<std::filesystem::path> keep;   // inside install: left where they are (the saves the player keeps)
    std::vector<std::filesystem::path> remove; // besides install: the copy, the saves elsewhere
    bool hide = false;                         // the entry stays, hidden (a Recomp Launcher install not adopted again)
};

// Folders that are never removed, nor any folder holding one: the drives, the player's home and its known folders,
// the launchers' own data, the folder Infinity installs games in.
std::vector<std::filesystem::path> GuardedFolders(const std::filesystem::path &launcher_data, const std::filesystem::path &recomplauncher_data);

// path is folder or inside it (lexically, letter case aside on Windows).
bool PathWithin(const std::filesystem::path &path, const std::filesystem::path &folder);
// A path no uninstall may remove: a drive or a share's root, one of guarded, or a folder holding one of them.
bool PathGuarded(const std::filesystem::path &path, const std::vector<std::filesystem::path> &guarded);
// On another computer: a \\server\share path, or (Windows) a drive mapped to one.
bool PathOnNetwork(const std::filesystem::path &path);

// The saves a recomp's manifest names (its "saves", through the install's placeholders; * and ? in a name match
// files), those there now.
std::vector<std::filesystem::path> FindSaves(const InstallFacts &facts);

// What uninstalling game would do. recomplauncher: its install is Recomp Launcher's. guarded: GuardedFolders and the
// other games' installs.
UninstallPreview PreviewUninstall(const LibraryGame &game, bool recomplauncher, const std::vector<std::filesystem::path> &guarded);

// The paths the choices touch: the install (not Recomp Launcher's unless chosen), the saves in it kept unless chosen, the
// copy and the saves elsewhere when chosen and allowed. Nothing guarded.
UninstallPlan PlanUninstall(const UninstallPreview &preview, const UninstallChoices &choices, const std::vector<std::filesystem::path> &guarded);

// Removes what the plan says. false with error set when something could not be removed (the rest is still tried).
bool CarryOut(const UninstallPlan &plan, std::string *error);

} // namespace infinity::core::games
