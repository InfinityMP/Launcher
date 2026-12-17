#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/games/SettingsSchema.h"

namespace infinity::core::games {

// Everything the launcher knows about a supported game, as data (data/games/<id>/game.json, built into the launcher).
// Shared code never names a game: what differs between recomps is here, or in the protocol a descriptor names.

enum class Platform { WindowsX64, LinuxX64, LinuxArm64 };
std::string_view PlatformName(Platform p); // "windows-x64", "linux-x64", "linux-arm64"
std::optional<Platform> ParsePlatform(std::string_view name);

enum class AssetKind { Zip, AppImage };

// A file of a GitHub release, pinned: it is downloaded only if its size and SHA-256 match.
struct ReleaseAsset {
    std::string repo;        // "adriadam10/mkw-recomp"
    std::string tag;         // "v0.1.26"
    std::string name;        // "mkw-recomp-0.1.26-windows-x64.zip"
    uint64_t size = 0;
    std::string sha256;      // lower-case hex
    AssetKind kind = AssetKind::Zip;
    std::string strip;       // a folder inside the archive whose contents go to the install folder ("mkw-recomp/")
    bool needs_avx2 = true;  // false: the variant for CPUs without AVX2
    std::string Url() const; // https://github.com/<repo>/releases/download/<tag>/<name>
};

// A program to run. Every string may hold placeholders, replaced when it runs:
//   {install} the recomp's folder   {game} its game/data folder   {source} the player's copy
//   {jobs} CPU threads to use        {mods} the mods folder          {exe} the build's executable
struct CommandSpec {
    std::string program;                     // relative to {install} unless absolute
    std::vector<std::string> args;
    std::map<std::string, std::string> env;
    std::string cwd = "{install}";
};

// The recomp built for one platform.
struct Build {
    Platform platform = Platform::WindowsX64;
    std::vector<ReleaseAsset> assets;        // the variants (AVX2, no AVX2); the first that fits the CPU is used
    std::string executable;                  // relative to {install}: what Play starts
};

// What the player must supply: their own copy of the game.
struct CopyRule {
    std::string title_id;                    // the Switch 2 title id, for messages and checks
    std::vector<std::string> versions;       // accepted game versions ("1.9.0")
    bool folder = true;                      // exefs/ + romfs/
    bool nup = false;                        // a .nup file
    bool nx = false;                         // a .nx file
    std::string hint;                        // what to tell the player ("Your own dump of Star Fox 2.0.0 as a .nup")
};

// What the player's computer needs.
struct Needs {
    uint64_t disk_bytes = 0;                 // free space for the install and its build
    uint64_t memory_bytes = 0;               // RAM (+ page file) the build needs
    int setup_minutes = 0;                   // about how long the first build takes on a 6-core PC (0: unknown)
    bool vulkan_1_3 = true;
};

enum class SetupProtocol { MkwLines, StarFoxLines, MtfJson };

// The build from the player's copy: a child process that prints its progress.
struct SetupSpec {
    CommandSpec command;
    SetupProtocol protocol = SetupProtocol::MkwLines;
    std::string done_marker;                 // relative to {game}: present once the build finished ("" none)
    std::vector<std::string> steps;          // the protocol's step names in order (for the progress bar)
    std::map<std::string, std::string> errors; // error code -> what to tell the player
};

// How the game ends: what an exit code means.
struct ExitMeaning {
    int code = 0;
    std::string meaning;                     // "The game stopped with an error"
    bool crash = false;
    bool out_of_memory = false;
};

struct LaunchSpec {
    CommandSpec command;
    std::optional<CommandSpec> before;       // runs first each time, and must succeed (Star Fox's --precompile)
    std::vector<ExitMeaning> exits;
    std::vector<std::string> logs;           // relative to {game}: newest first, what a report and the crash screen read
    std::string fatal_prefix = "FATAL:";     // a log line starting with it says why the game stopped
};

struct ConfigSpec {
    std::string file;                        // the ini, relative to {game} ("mkw.ini")
    std::string env_prefix;                  // "MKW_": an env var with it overrides the file (shown locked)
    std::string mods_key = "MODS";           // the ini key listing the enabled mods
};

// The Infinity multiplayer mod for the game.
struct ModSpec {
    std::string id;                          // its folder under mods/ ("mkwmp")
    std::string name;                        // "MKWMP"
    std::map<Platform, ReleaseAsset> assets; // one package may serve several platforms (same asset twice)
    std::string mods_dir = "{game}/mods";
    std::vector<std::string> launch_args;    // added to the launch ("--mod", "mkwmp")
    bool needs_rebuild = false;              // installing it changes code (Star Fox's hooks): build again after
};

// How to recognise an install of this recomp that the launcher did not make (Recomp Launcher's, by hand...).
struct InstallProof {
    std::vector<std::string> files;          // all must exist, relative to the folder looked at
    std::string game_dir = ".";              // where {game} is, relative to that folder
    std::string version_file;                // relative to the folder: holds the version ("" none)
    std::vector<std::string> built;          // all exist once its build finished (relative to {game})
};

struct GameDescriptor {
    std::string id;                          // "mkw"
    std::string name;                        // "Mario Kart World"
    std::string server_game;                 // the network's id for it ("mkwmp")
    std::string recomp_name;                 // "mkw-recomp", for messages
    std::string tile_seed;                   // the tile's gradient ("#0".."#7")
    std::vector<Build> builds;
    CopyRule copy;
    Needs needs;
    SetupSpec setup;
    LaunchSpec launch;
    ConfigSpec config;
    ModSpec mod;
    std::vector<InstallProof> proofs;
    SettingsSchema settings;

    // The build for a platform, or null when the recomp has none (a Windows build then runs through Proton/Wine).
    const Build *BuildFor(Platform p) const;
};

} // namespace infinity::core::games
