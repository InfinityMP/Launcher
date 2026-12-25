#pragma once

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/games/ApprovedMods.h"
#include "core/games/FirstApps.h"
#include "core/games/GamePacks.h"
#include "core/games/Library.h"

// The games and online mods the launcher has: developers publish them as apps of the network, Infinity approves each version,
// and its infinity.json describes the game whole: the recomp, how it is set up and starts, and the mod if its multiplayer is one
// (docs/infinity-manifest.md). Of several apps with one game, the first on the list has it; the others can be mods for the same
// recomp. A manifest is a developer's word: it counts only as part of an approved, sealed version, and what the launcher knows
// better (the app's files, their versions, whose app it is) is never taken from it. A game library in a folder (--library) is a
// developer's own, and comes first.
namespace infinity::core::games {

// One of the online mods a game can be played with.
struct ModOption {
    std::string app;     // its app on the network
    std::string name;    // "MKWMP", or the app's name for a recomp that has its multiplayer built in
    std::string authors; // "Ann, Bob" ("" not told)
    bool in_use = false; // the one the game is described with now
};
using ModOptions = std::map<std::string, std::vector<ModOption>, std::less<>>; // by game id, whose the game is first

struct LiveLibrary {
    PackSet packs;                                             // the library's games in their order, then the others
    ModOptions options;
    std::map<std::string, uint64_t, std::less<>> steamgriddb;  // a game's number there, for the art the library does not have
    std::map<std::string, std::string, std::less<>> described_by; // the app a game is described by now, whose words it has (AppTexts.h)
    std::vector<std::pair<std::string, std::string>> left_out; // the apps not taken, and why
};

// The library's games as they are, then those of the apps: each described whole by the one it is played with. Apps for the same
// recomp are one game with several online mods. `library` must outlive the answer. mine: what each of the player's games is played
// with; an app that is no longer listed is taken for those alone.
LiveLibrary MergeLive(const PackSet &library, const std::vector<DescribedApp> &apps, const GameApps &mine, const FirstApps &first = AppsFromBefore());

// What each of the player's games is played with: as their library has it, and for one from before a game came as an app, the
// app of the mod it had then.
GameApps PlayedWith(GameApps apps, const std::vector<LibraryEntry> &entries, const FirstApps &first = AppsFromBefore());

// Whether this launcher can read that version's manifest. false with `why`, in words for its developer.
bool ReadableManifest(const ApprovedBuild &build, const std::string &manifest, std::string_view launcher_version, std::string *why);

// Whether that version of an app, readable, finds its place among the others of the list, in their order. false with `why`.
bool JoinsLibrary(const DescribedApp &app, const std::vector<DescribedApp> &others, const PackSet &library, std::string *why, const FirstApps &first = AppsFromBefore());

// --check-manifest: what is wrong with an infinity.json, as the launcher would take it ("" nothing); `said`: what it is.
// others: the apps of the list. app: the id of the app it is of ("" not told: what depends on that is said).
std::string CheckManifest(const std::string &manifest, const std::vector<DescribedApp> &others, const PackSet &library, std::string_view launcher_version,
                          const std::string &app, std::string *said);

} // namespace infinity::core::games
