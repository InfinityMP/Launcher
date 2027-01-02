#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/games/GameDescriptor.h"
#include "core/games/Placeholders.h"

namespace infinity::core::games {

// A folder that holds the player's saves of a game.
struct SavesPlace {
    std::filesystem::path data; // what {data} would be
    long long last_used = 0;    // when a save in it last changed, seconds since 1970 UTC (0 unknown)
};

// What a folder holds, against what Infinity needs to play a game online there. Files only: nothing is run.
// The file of an install that names the system of the package unpacked there ("windows-x64", "linux-x64").
inline constexpr const char *kBuildMarker = ".infinity-build";

struct InstallFacts {
    const GameDescriptor *game = nullptr;  // null: not a supported game
    std::filesystem::path install;         // {install}
    std::string repo;                      // the recomp its recomplauncher.json names ("" when it has none)
    std::string version;                   // what its version file says ("" unknown)
    bool accepted = false;                 // its recomp runs the Infinity mod as it is
    bool needs_swap = false;               // the game, from a recomp without mod support: our package must replace it
    bool installed = false;                // the recomp's program is there (a start candidate exists)
    bool set_up = false;                   // its prepare.done files all exist (a recomp without a setup: it is installed)
    bool set_up_in_place = false;          // and that by the game's in-place setup: it reads the player's copy where it is
    bool mod_installed = false;            // the Infinity mod's folder is there
    std::string mod_version;               // what its mod.json says ("" unknown); of an approved file, the version approved
    std::string mod_sha256;                // another author's mod: the approved file it was unpacked from ("" not by the launcher)
    bool mod_away = false;                 // one taken back waits outside the mods folder
    std::string mod_away_sha256;           // and the approved file it was unpacked from ("" its folder does not say)
    std::string mod_taken_sha256, mod_taken_version; // the last approved file installed here (LibraryEntry::mod_sha256; the version alone: elsewhere)
    bool mod_held = false;                 // the player chose that version of the mod (LibraryEntry::mod_held): it stays
    std::optional<RecompManifest> manifest; // the install's own recomplauncher.json, when it has one
    RecompPaths paths;                     // the parts the player keeps elsewhere (empty: the recomp's own places)
    // {data}, when the player chose none: where the install's own files say the recomp keeps it (it goes there itself),
    // else the folder found in use, else {install}/recompdata.
    std::filesystem::path recorded_data, found_data;
    // Two or more when several folders hold saves and nothing says which are the player's (the newest first): they are
    // asked before the game starts or is set up, never guessed for.
    std::vector<SavesPlace> saves_places;

    std::filesystem::path windows_appdata; // %APPDATA% of the Wine prefix it runs in (Proton, Wine); empty: this computer's
    // The recomp installed is a Windows build ({exe} = ".exe", {lib} = ".dll"): always on Windows; elsewhere as the
    // package unpacked here said (kBuildMarker), else when the program its start names with ".exe" is the one there.
    bool windows_build =
#if defined(_WIN32)
        true;
#else
        false;
#endif

    // One of the player's own whose manifest names files of theirs: those they gave (GiveFiles), "game" their copy, and whether
    // one it reads each time it starts is not there (they are asked for it).
    InputPaths given;
    bool wants_files = false;

    // The manifest to use: the install's own, else the built-in one.
    const RecompManifest &Manifest() const { return manifest ? *manifest : game->manifest; }
    // Its placeholders, with the player's own places: what every path of the game is read through.
    // {player_folder}: the folder of the player the recomp plays as (InfinityProfile::player_folder).
    Placeholders Places() const;
    // The player's own places, with {data} where this install keeps it when the player chose none.
    RecompPaths Paths() const {
        RecompPaths p = paths;
        if (p.data.empty()) p.data = recorded_data.empty() ? found_data : recorded_data;
        return p;
    }
    // The program that starts the game (Placeholders::Program: it may not be there).
    std::filesystem::path Program() const;
    // The recomp's own front-end program in this install (InfinityProfile::front_end), or empty: none, or the game's own.
    std::filesystem::path FrontEndProgram() const;
    // Whether the caret has something else to open: a front end Play goes past (another program here, or the game's
    // own with other arguments or environment).
    bool HasFrontEnd() const;
    // The folder mods go in: the player's own, else the game's (InfinityProfile::ModsDir).
    std::filesystem::path ModsDir() const;
};

// The files the player gave a game of their own, which its start may name (InstallFacts::given). Nothing for another game: its
// setup has taken what it needs of them.
void GiveFiles(InstallFacts &facts, const std::filesystem::path &copy, const InputPaths &others);

// Whether the pinned mod must be installed: missing, or older than the pin. A newer one (the mod updates itself, and
// online play needs its newest version) is never replaced by an older pin, nor is the version the player chose. Never for
// another author's mod: the game plays without it, and it comes as Infinity approves it (ApprovedMods.h).
bool ModNeedsInstall(const InstallFacts &facts);

// true when version a is newer than b, number by number ("2.0.15" > "2.0.9"); text around the numbers is ignored.
bool VersionNewer(const std::string &a, const std::string &b);

// Looks at a folder: is it a supported recomp's install, from which repo, set up or not, with our mod or not.
// The folder may be {install} itself, or its recompdata/ (a player who picks the inner folder).
InstallFacts InspectInstall(const IGameCatalog &catalog, const std::filesystem::path &folder);

// The same, for a folder known to hold one game (a record of ours, a Recomp Launcher entry matched by repo), with the
// parts the player keeps elsewhere. repo: where another launcher says the folder's recomp is from, for a folder with no
// recomplauncher.json of its own ("": ours is assumed).
InstallFacts InspectInstall(const GameDescriptor &game, const std::filesystem::path &folder, const RecompPaths &paths = {},
                            const std::string &repo = "");

} // namespace infinity::core::games
