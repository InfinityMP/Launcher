#pragma once

#include <algorithm>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/games/ApprovedMods.h"
#include "core/games/FirstApps.h"
#include "core/games/GamePacks.h"
#include "core/games/Library.h"

// The games and online mods the launcher has: developers publish them as apps of the network, each version is on Infinity's list,
// and its infinity.json describes the game whole: the recomp, how it is set up and starts, and the mod if its multiplayer is one
// (docs/infinity-manifest.md). An app is of the game whose number on SteamGridDB its developer gave: those with one number are one
// game here, and the player chooses which to play, a recomp or a mod with its recomp. No app has a game before the others: a new
// player is offered the first on the list. A manifest is a developer's word: it counts only as the file the list names for a version, and what the launcher knows
// better (the app's files, their versions, whose app it is) is never taken from it. A game library in a folder (--library) is a
// developer's own, and comes first.
namespace infinity::core::games {

// One of the apps a game can be played with.
struct ModOption {
    std::string app;     // its app on the network
    std::string name;    // the mod's ("MKWMP"), or for a recomp that has its multiplayer built in the recomp's
    std::string authors; // a mod's as its developer says ("Ann, Bob", "" not told); such a recomp's is the owner of the repository it is installed from
    bool in_use = false; // the one the game is described with now
    std::string repo;    // the recomp's repository
    std::string recomp;  // what it is installed as: those with the same one share an install, each mod in its turn
    GameFiles files;     // the game as this app describes it (the live library keeps the bytes)
    std::string developer; // whose app it is
    bool trusted = false;  // ApprovedBuild::trusted: false is a community mod
    std::string recomp_name; // the recomp the mod runs on ("Mario Kart World Recompiled"); "" the app is the recomp, without a mod
    std::vector<Platform> systems; // those it has a build for: of the recomp, and of the mod where it is one
    const std::string &Recomp() const { return recomp_name.empty() ? name : recomp_name; }
    std::string Title() const { return recomp_name.empty() || recomp_name == name ? name : recomp_name + " + " + name; } // both, where there are two
    bool BuiltFor(Platform system) const { return std::find(systems.begin(), systems.end(), system) != systems.end(); }
    // Who it is by, as the player is told. "authors" is what the developer typed, so a community mod goes by its developer's own name.
    std::string By() const { return trusted && !authors.empty() ? authors : developer; }
};
using ModOptions = std::map<std::string, std::vector<ModOption>, std::less<>>; // by game id, in the list's order

struct LiveLibrary {
    PackSet packs;                                             // the library's games in their order, then the others
    ModOptions options;
    std::map<std::string, uint64_t, std::less<>> steamgriddb;  // a game's number there, for the art the library does not have
    std::map<std::string, std::string, std::less<>> described_by; // the app a game is described by now, whose words it has (AppTexts.h)
    std::vector<std::pair<std::string, std::string>> left_out; // the apps not taken, and why
};

// The library's games as they are, then those of the apps: each described whole by the one it is played with. `library` must
// outlive the answer. mine: what each of the player's games is played with; entries: the library's, those aside too. An app that is no
// longer listed is taken for those alone. A game whose app is not there at all goes to another one for the same recomp, or waits.
LiveLibrary MergeLive(const PackSet &library, const std::vector<DescribedApp> &apps, const GameApps &mine, const FirstApps &first = AppsFromBefore(),
                      const std::vector<LibraryEntry> &entries = {});

// What each of the player's games is played with: as their library has it, and for one from before a game came as an app, the
// app of the mod it had then.
GameApps PlayedWith(GameApps apps, const std::vector<LibraryEntry> &entries, const FirstApps &first = AppsFromBefore());

// Whether this launcher can read that version's manifest. false with `why`, in words for its developer.
bool ReadableManifest(const ApprovedBuild &build, const std::string &manifest, std::string_view launcher_version, std::string *why);

// Whether that version of an app, readable, can be beside the others of the list, in their order. false with `why`.
bool JoinsLibrary(const DescribedApp &app, const std::vector<DescribedApp> &others, const PackSet &library, std::string *why, const FirstApps &first = AppsFromBefore());

// --check-manifest: what is wrong with an infinity.json, as the launcher would take it ("" nothing); `said`: what it is.
// others: the apps of the list. app: the id of the app it is of ("" not told: what depends on that is said).
std::string CheckManifest(const std::string &manifest, const std::vector<DescribedApp> &others, const PackSet &library, std::string_view launcher_version,
                          const std::string &app, std::string *said);

} // namespace infinity::core::games
