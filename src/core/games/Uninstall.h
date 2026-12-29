#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/games/GameLibrary.h"
#include "core/games/PlayerFiles.h"
#include "core/system/FileTree.h"

namespace infinity::core::games {

using system::PathWithin;

// What uninstalling a game takes away, as the player chooses. With none of it the game only leaves Home.
struct UninstallChoices {
    bool install = false;  // the install: the program and the game's data in its folder
    bool saves = false;    // the recomp's saves
    bool settings = false; // the recomp's settings files
    bool copy = false;     // the copy of the game the setup was given
};

// What uninstalling a game would do, for the player to choose from. Each extra comes with why it cannot be taken ("" it
// can).
struct UninstallPreview {
    std::string blocker;                       // "playing", "setting-up": nothing can be uninstalled now
    std::filesystem::path install;
    // Whose the install is: Infinity's, Recomp Launcher's, or a folder the player picked.
    LibraryEntry::Origin owner = LibraryEntry::Origin::Infinity;
    std::filesystem::path copy;                // the copy the setup was given ("" not known)
    bool copy_on_network = false;              // on another computer (a network share)
    std::string copy_blocker;                  // "unknown", "missing", "unsafe"
    std::vector<std::filesystem::path> saves;  // the saves there are now
    std::string saves_blocker;                 // "unknown" (the recomp names no place), "none" (none there), "unsafe"
    std::vector<std::filesystem::path> settings; // the settings files there are now; none of them is among saves
    std::string settings_blocker;              // as saves_blocker
};

// The paths an uninstall touches, and nothing else.
struct UninstallPlan {
    std::filesystem::path install;            // its contents go, then the folder when nothing is kept ("" not touched)
    std::vector<std::filesystem::path> keep;   // left where they are, in whatever else goes (the saves and settings the player keeps)
    std::vector<std::filesystem::path> remove; // besides install, or in something of it that is kept: the copy, saves, settings
    bool hide = false;                         // the entry stays, hidden (a Recomp Launcher install not adopted again)
};

// Folders that are never removed, nor any folder holding one: the drives, the player's home and its known folders,
// the launchers' own data, the folder Infinity installs games in.
std::vector<std::filesystem::path> GuardedFolders(const std::filesystem::path &launcher_data, const std::filesystem::path &recomplauncher_data);

// A path no uninstall may remove: a drive or a share's root, one of guarded, or a folder holding one of them.
bool PathGuarded(const std::filesystem::path &path, const std::vector<std::filesystem::path> &guarded);
// On another computer: a \\server\share path, (Windows) a drive mapped to one, or (Linux) a folder on a network mount
// (cifs, smb3, nfs, KDE's kio-fuse, GVfs, sshfs).
bool PathOnNetwork(const std::filesystem::path &path);
// The network file system a path is on, by the mount table's text (/proc/self/mounts: "device point type ..."): the
// longest mount point holding the path decides. "" when it is a local one.
std::string NetworkMountType(const std::string &path, std::string_view mounts);

// What uninstalling game would do. recomplauncher: its install is Recomp Launcher's. guarded: GuardedFolders and the
// other games' installs.
UninstallPreview PreviewUninstall(const LibraryGame &game, bool recomplauncher, const std::vector<std::filesystem::path> &guarded);

// The paths the choices touch: the install when chosen, the saves and settings in it kept unless chosen too, those elsewhere and
// the copy when chosen and allowed. Nothing guarded.
UninstallPlan PlanUninstall(const UninstallPreview &preview, const UninstallChoices &choices, const std::vector<std::filesystem::path> &guarded);

// Removes what the plan says. false with error set when something could not be removed (the rest is still tried).
bool CarryOut(const UninstallPlan &plan, std::string *error);

} // namespace infinity::core::games
