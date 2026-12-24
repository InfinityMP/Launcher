#pragma once

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/games/ApprovedMods.h"
#include "core/games/GamePacks.h"
#include "core/games/Library.h"

// The games and online mods that come by themselves: developers publish them as apps of the network, Infinity approves each
// version, and its infinity.json says which game it is for, how that is set up and how it starts (docs/infinity-manifest.md).
// Here they join the game library: a mod for a game the library has becomes one of that game's mods, and a game it does not
// have is added to it. A manifest is a developer's word: it counts only as part of an approved, sealed version, and what the
// launcher knows better (the files, their versions, whose app it is) is never taken from it.
namespace infinity::core::games {

// One of the online mods a game can be played with.
struct ModOption {
    std::string app;     // its app on the network; "": the game library's own, which has none yet
    std::string name;    // "MKWMP", or the app's name for a recomp that has its multiplayer built in
    std::string authors; // "Ann, Bob" ("" not told)
    bool in_use = false; // the one the game is described with now
};
using ModOptions = std::map<std::string, std::vector<ModOption>, std::less<>>; // by game id, the library's own first

struct LiveLibrary {
    PackSet packs;                                             // the library's games in their order, then the others
    ModOptions options;
    std::map<std::string, uint64_t, std::less<>> steamgriddb;  // a game's number there, for the art the library does not have
    std::vector<std::pair<std::string, std::string>> left_out; // the apps not taken, and why
};

// `library` must outlive the answer. mine: what each of the player's games is played with; an app that is no longer listed is
// taken for those alone.
LiveLibrary MergeLive(const PackSet &library, const std::vector<DescribedApp> &apps, const GameApps &mine);

// Whether this launcher can read that version's manifest. false with `why`, in words for its developer.
bool ReadableManifest(const ApprovedBuild &build, const std::string &manifest, std::string_view launcher_version, std::string *why);

// Whether that version of an app, readable, finds its place in this library. false with `why`.
bool JoinsLibrary(const DescribedApp &app, const PackSet &library, std::string *why);

// --check-manifest: what is wrong with an infinity.json, as the launcher would take it ("" nothing); `said`: what it is.
// app: the id of the app it is of ("" not told: what depends on that is said).
std::string CheckManifest(const std::string &manifest, const PackSet &library, std::string_view launcher_version, const std::string &app, std::string *said);

} // namespace infinity::core::games
