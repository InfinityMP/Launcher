#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/games/NupPackage.h"
#include "core/games/RecompManifest.h"

namespace infinity::core::games {

// A game whose infinity.json has "nup_copy" says which titles each of its setup's files holds: the base game and its
// update stacked in one .nup, or each in its own. The player gives them as they have them, in one file or in several; what
// is not as the setup wants it is joined or split first.

// The player's further .nup files, for a setup that takes one: input ids that begin with this ("nup.more", "nup.more2").
// They are never remembered, nor given to the setup.
inline constexpr const char *kNupMore = "nup.more";

struct NupOutput {
    std::filesystem::path file; // a new one, beside those it is made of
    std::vector<NupPick> titles;
};

// The files to make, and what goes once each was compared with what it was made of.
struct NupWork {
    std::vector<NupOutput> outputs;
    std::vector<std::filesystem::path> replaced; // only files whose every title is in an output
    bool splits = false;                         // else it joins
    uint64_t bytes = 0;                          // about what the outputs take: that much has to be free
    bool Makes(const std::filesystem::path &file) const;
};

struct NupLook {
    enum class Verdict {
        Ready,       // the files do as they are
        Convert,     // work first
        NeedsBase,   // none of them has the base game
        NeedsUpdate, // none of them has an update
        Unreadable,  // file is no .nup, or not all of it
        OtherGame,   // file is another game's
    } verdict = Verdict::Ready;
    std::filesystem::path file; // the wrong one
    InputPaths given;           // what each input of nup_copy gets (Ready, Convert)
    NupWork work;
    bool Good() const { return verdict == Verdict::Ready || verdict == Verdict::Convert; }
};

// The files are the player's .nup files, as given ("game" first). An update other than the one wanted does when the wanted
// one is not among them: the recomp's setup says what it makes of it.
NupLook LookAtNups(const NupCopy &want, const std::vector<std::filesystem::path> &files);

bool IsNup(const std::filesystem::path &file);

} // namespace infinity::core::games
