#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "core/games/GameCatalog.h"
#include "core/games/GameDescriptor.h"

namespace infinity::core::games {

// What a folder holds, against what Infinity needs to play a game online there. Files only: nothing is run.
struct InstallFacts {
    const GameDescriptor *game = nullptr;  // null: not a supported game
    std::filesystem::path install;         // {install}
    std::string repo;                      // the recomp its recomplauncher.json names ("" when it has none)
    std::string version;                   // what its version file says ("" unknown)
    bool accepted = false;                 // its recomp runs the Infinity mod as it is
    bool needs_swap = false;               // the game, from a recomp without mod support: our package must replace it
    bool installed = false;                // the recomp's program is there (a start candidate exists)
    bool set_up = false;                   // its prepare.done files all exist
    bool mod_installed = false;            // the Infinity mod's folder is there
    std::string mod_version;               // what its mod.json says ("" unknown)
    std::optional<RecompManifest> manifest; // the install's own recomplauncher.json, when it has one

    // The manifest to use: the install's own, else the built-in one.
    const RecompManifest &Manifest() const { return manifest ? *manifest : game->manifest; }
};

// Whether the pinned mod must be installed: missing, or older than the pin. A newer one (the mod updates itself, and
// online play needs its newest version) is never replaced by an older pin.
bool ModNeedsInstall(const InstallFacts &facts);

// true when version a is newer than b, number by number ("2.0.15" > "2.0.9"); text around the numbers is ignored.
bool VersionNewer(const std::string &a, const std::string &b);

// Looks at a folder: is it a supported recomp's install, from which repo, set up or not, with our mod or not.
// The folder may be {install} itself, or its recompdata/ (a player who picks the inner folder).
InstallFacts InspectInstall(const IGameCatalog &catalog, const std::filesystem::path &folder);

// The same, for a folder known to hold one game (a record of ours, a Recomp Launcher entry matched by repo).
InstallFacts InspectInstall(const GameDescriptor &game, const std::filesystem::path &folder);

} // namespace infinity::core::games
