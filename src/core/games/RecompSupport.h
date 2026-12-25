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

// Infinity's own recomp: a repository of Infinity's organisation on GitHub (InfinityMP). Every release of one is supported
// and the launcher keeps it up to date by itself; another author's (adriadam10, Vnnc1) is offered, its other releases of
// unknown support.
bool OwnRepo(std::string_view repo);
bool OwnRecomp(const InstallFacts &facts); // the folder's recomp (its manifest's repo; else the game's)
// Whether both are of one account on GitHub.
bool SameOwner(std::string_view a, std::string_view b);
bool OwnMod(const ModSpec &mod);           // the game library's own online mod; one that is an app comes as Infinity approves it (ApprovedMods.h)

// The update the launcher takes by itself: Infinity's own recomp's latest release when newer than the folder's (or, not
// installed yet, than the pinned one), with a file for this computer, and no version the player chose held.
std::optional<ReleaseAsset> AutoUpdate(const InstallFacts &facts, const LibraryEntry &entry, const HostFacts &host, const update::Release &latest);
// Infinity's own online mod's: every release is supported, so its latest when newer than the one installed (or, before it
// is, than the pinned one); never over a version the player chose. Neither update is ever a pre-release.
std::optional<ReleaseAsset> AutoModUpdate(const InstallFacts &facts, const update::Release &latest);

// Whether a version the player chose stays, no automatic update replacing it: one older than the latest (or the latest
// is not known). The latest, or a pre-release newer than it, goes on to the next finished version by itself.
bool Holds(const std::string &chosen, const std::optional<update::Release> &latest);

// The repository the game's recomp is released from: the pinned package's.
std::string RecompRepo(const InfinityProfile &profile);

// The file of `release` for this computer, as the pinned package names it with the release's version in place of the
// pinned one ("mkw-recomp-0.1.26-windows-x64.zip" in 0.1.27: "mkw-recomp-0.1.27-windows-x64.zip"), unpacked the
// same way. Nothing when the release has no such file, or GitHub gave it no SHA-256 (it is never installed unchecked).
std::optional<ReleaseAsset> UpdateAsset(const InfinityProfile &profile, const HostFacts &host, const update::Release &release);


// The version of the recomp the launcher installed in an entry's folder, for a recomp that does not write it: the one
// recorded with its package, else the pinned one when the package is a pinned build. "" when it is not known.
std::string RecordedVersion(const LibraryEntry &entry, const InfinityProfile &profile);

// Infinity's own online mod's file in `release` of its repository, as the pinned one names it with the release's version in
// place of the pinned one ("mkwmp-mod-2.0.15.zip" in 2.0.17: "mkwmp-mod-2.0.17.zip"). Nothing without such a file or its
// SHA-256 from GitHub, and nothing of another author's mod: GitHub tells the hash of whatever file they put there last.
std::optional<ReleaseAsset> ModUpdateAsset(const ModSpec &mod, const update::Release &release);

// Whether `latest` is newer than the folder's recomp (one that does not say its version: than the pinned one).
bool IsNewer(const update::Release &latest, const InstallFacts &facts);

} // namespace infinity::core::games
