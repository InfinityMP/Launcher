#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/games/InstallInspector.h"
#include "core/system/Runner.h"

namespace infinity::core::games {

// What a folder needs before the game plays online, item by item: the checklist the game page shows and the plan the
// setup job runs. Decided from the folder's files and this computer; nothing is done here.
struct SetupPlan {
    const ReleaseAsset *package = nullptr; // to download and unpack (a new install, or a recomp swapped for ours)
    bool swap = false;                     // the folder holds another build of the recomp: ours replaces its program
    bool update = false;                   // the package is a release the player chose (an update of the recomp)
    bool install_mod = false;
    std::optional<ReleaseAsset> mod;       // the online mod's release chosen, or another author's approved file (none: the pinned one)
    bool build = false;                    // the recomp's setup must run (not set up, the mod changes its code, or an update)
    bool check = false;                    // build, after an update that is said to need none: to be sure of it (SetupRequest::check)
    bool needs_copy = false;               // the build needs the player's copy of the game
    bool pick_files = false;               // only the player's files are to be picked, which the game reads as they are (one of their own)
    Platform platform = Platform::WindowsX64; // the package's platform (Windows on Linux: through Proton/Wine)
    bool needs_compat_runner = false;      // a Windows package on Linux
    std::string blocker;                   // why it cannot go on ("" none): "no-package", "no-runner", GameService's "no-linux" (no build for this system)
    bool Empty() const { return !package && !install_mod && !build && !pick_files; }
};

// This computer, as far as a plan needs it.
struct HostFacts {
    Platform platform = Platform::WindowsX64;
    bool avx2 = true;
    bool has_compat_runner = false;        // a Proton or Wine was found (Linux)
};

HostFacts CurrentHost(const system::SystemReport &report);

// The package of the game for this computer: its own platform first, else (Linux) the Windows one; the AVX2 variant
// when the CPU runs it, else the one without.
const ReleaseAsset *ChoosePackage(const InfinityProfile &profile, const HostFacts &host, Platform *platform);

// fresh: the folder is new (Install it for me). chosen: a release of the recomp the player chose to install over it
// (null: the pinned package, when one is needed). chosen_mod: the same of the online mod; another author's is installed
// from it alone.
SetupPlan PlanSetup(const InstallFacts &facts, const HostFacts &host, bool fresh, const ReleaseAsset *chosen = nullptr,
                    const ReleaseAsset *chosen_mod = nullptr);

} // namespace infinity::core::games
