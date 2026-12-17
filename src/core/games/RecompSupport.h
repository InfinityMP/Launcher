#pragma once

#include <optional>
#include <string>

#include "core/games/InstallInspector.h"
#include "core/games/Library.h"
#include "core/games/SetupPlanner.h"
#include "core/update/Releases.h"

namespace infinity::core::games {

// Whether Infinity knows the recomp in a folder works with its online mod: the build Infinity pins (by its SHA-256
// when the launcher installed it, by its version otherwise). Any other build plays too; it is only not vouched for.
enum class RecompSupport {
    Supported, // the pinned build
    Unknown,   // another build (a newer release, a fork, a build of the player's own)
    Untold,    // the folder does not say which build it is: nothing is claimed
};

RecompSupport SupportOf(const InstallFacts &facts, const LibraryEntry &entry);

// The repository the game's recomp is released from: the pinned package's.
std::string RecompRepo(const InfinityProfile &profile);

// The file of `release` for this computer, as the pinned package names it with the release's version in place of the
// pinned one ("mkw-recomp-0.1.26-windows-x64.zip" in 0.1.27: "mkw-recomp-0.1.27-windows-x64.zip"), unpacked the
// same way. Nothing when the release has no such file, or GitHub gave it no SHA-256 (it is never installed unchecked).
std::optional<ReleaseAsset> UpdateAsset(const InfinityProfile &profile, const HostFacts &host, const update::Release &release);

// Whether `latest` is newer than the folder's recomp (one that does not say its version: than the pinned one).
bool IsNewer(const update::Release &latest, const InstallFacts &facts);

} // namespace infinity::core::games
