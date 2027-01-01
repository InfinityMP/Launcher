#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/games/RecompManifest.h"

namespace infinity::core::games {

// A supported game: its recomp's recomplauncher.json (what Recomp Launcher reads too) and, beside it, infinity.json:
// what the Infinity network adds (pinned packages, the multiplayer mod, how to recognise and adopt an install).
// Both are data built into the launcher; shared code never names a game.

enum class Platform { WindowsX64, LinuxX64, LinuxArm64 };
std::string_view PlatformName(Platform p); // "windows-x64", "linux-x64", "linux-arm64"
std::optional<Platform> ParsePlatform(std::string_view name);

enum class AssetKind { Archive, AppImage }; // Archive: a ZIP, RAR or 7z (system::ExtractArchive)

// A file of a GitHub release, pinned: it is used only if its size and SHA-256 match.
struct ReleaseAsset {
    std::string repo;        // "adriadam10/mkw-recomp"
    std::string tag;         // "v0.1.26"
    std::string name;        // "mkw-recomp-0.1.26-windows-x64.zip"
    uint64_t size = 0;
    std::string sha256;      // lower-case hex
    AssetKind kind = AssetKind::Archive;
    std::string strip;       // a leading folder whose contents are unpacked ("mkw-recomp/"); "*/" = the one top folder
    bool needs_avx2 = true;  // false: the variant for CPUs without AVX2
    std::string Url() const; // https://github.com/<repo>/releases/download/<tag>/<name>
};

// The recomp's package for one platform, pinned.
struct Package {
    Platform platform = Platform::WindowsX64;
    std::vector<ReleaseAsset> assets;        // the variants, AVX2 first: the first the CPU runs is used
};

enum class SetupProtocol {
    RecompLauncher, // "progress <0..1> <text>", "wrong-input <id> <reason>": Recomp Launcher's prepare protocol
    StarFoxLines,   // SpaceAnimalsRecomp's preparer.py: "@etape", "@progres"...
    Steps,          // "step <name>", "skip <name>", "progress <done> <total>", "done", "error <code> <detail>" (mkw-recomp)
    PercentLines,   // "@@P <percent> <stage>|<detail>", "@@E <message>", "@@D" (Metroid Dread's dread_setup.py)
};

// A setup that reads the player's copy where it is (a .nup on another disk or a network share) instead of copying it
// into the install: the recomp's prepare with other arguments, its own protocol and fewer files once done.
struct InPlaceSetup {
    SetupProtocol protocol = SetupProtocol::Steps;
    int steps = 0;                           // how many steps it reports (the progress bar's parts; 0 unknown)
    std::vector<std::string> drop_args;      // prepare.args left out ("--recomplauncher", "--romfs", "copy")
    std::vector<std::string> prepare_args;   // added instead ("--romfs", "link")
    std::vector<std::string> not_done;       // prepare.done files it never makes ("{data}/romfs")
    uint64_t disk_bytes = 0;                 // free space it needs
    // Run instead of prepare.program when one of these is in the install, lead_args first: what a wrapper would run,
    // for one that only runs the setup when given an argument drop_args leaves out (an AppImage's AppRun, which needs
    // --recomplauncher, which --romfs link refuses). None found: prepare.program, as it is.
    std::vector<std::string> program;
    std::vector<std::string> lead_args;
    std::map<std::string, std::string> env; // with that program: set for it ("LD_LIBRARY_PATH": "{install}/lib", as AppRun does)
};

// The player's copy may be the game's NSP files, which the launcher extracts first (NspExtractor.h) into the folder the
// recomp's setup takes (exefs/ and romfs/).
struct NspCopy {
    std::string title_id;                    // "010093801237C000": what the NSPs must be of
    std::string update;                      // the update the recomp is for, as the player knows it ("2.1.0"); "" none
};

// The player's copy is .nup files: which titles of the game each file the setup asks for holds (NupLayout.h). Several of
// them in one is a stacked package; the player may have them in other files than the setup wants.
struct NupCopy {
    uint64_t title_id = 0;                                // the base game's
    std::map<std::string, std::vector<uint32_t>> inputs;  // input id -> versions, the base game (0) first
};

// The Infinity multiplayer mod for the game: a zip that is its folder, or holds it as <id>/, unpacked as
// <mods folder>/<id>/ (an update keeps the files its mod.json lists in "keep", and its online settings).
struct ModSpec {
    std::string id;                          // "mkwmp"
    std::string name;                        // "MKWMP"
    std::string version;
    ReleaseAsset asset;
    // Another author's mod: its app on the network ("starblazer"). Its files are then those Infinity approved of that app
    // (ApprovedMods.h), never `asset`, which only says whose it is; without an app it is not installed at all.
    std::string app;
    // The launcher installed this mod itself before it came as an app: a copy without the approved mark is its own, and is kept
    // up to date by the version it says.
    bool adopts = false;
    std::string mods_dir = "{data}/mods";
    std::vector<std::string> launch_args;    // added to start.args ("--mod", "mkwmp")
    bool needs_rebuild = false;              // it changes the game's code (a hooks.txt): set up again after
    // Where the mod keeps its online settings, which the launcher fills before each start so the game goes online as
    // the launcher's player, on the server picked for it: the file (placeholders) and its keys ("" a key not written).
    struct Online {
        std::string settings;                // "{data}/profile/mod-settings/mkwmp.ini"
        std::string server_key = "server";   // the seat server ("seat" where "server" is a lobby's host)
        std::string identity_key = "identity";
        std::string beholder_key = "beholder";
        std::string store_key = "infinity.store"; // "1": the account from the shared store (the launcher's sign-in)
        // the account itself, there from the game's first moment (the store is read a moment later)
        std::string name_key = "pin_name";        // the gamertag
        std::string secret_key = "pin";           // this device's key; "": the mod only shows the name (no account)
        std::string consent_key = "consent18";    // "1": the privacy policy is accepted
        std::string discord_key = "pin_discord";  // "1": signed in with Discord
    };
    std::optional<Online> online;
};

// Another way an install of the game can look (the recomp's own release and setup, not Recomp Launcher's): the files
// that say it is this game, the ones its setup leaves when done, and where its version is.
struct InstallLayout {
    std::vector<std::string> proof;  // relative to {install}, all there
    std::vector<std::string> done;   // placeholders; in place of the manifest's prepare.done
    std::string version_file;        // relative to {install}
    std::string data;                // {data} for this layout, in place of {install}/recompdata (\"\": that one)
};

// A setting the recomp gets when the player has none (the redesigned interface): written before each start, only
// while the key is absent.
struct SettingDefault {
    std::string file;    // placeholders: "{data}/mkw.ini"
    std::string section; // where a new key goes
    std::string key, value;
};

// The recomp's own tool that installs a mod archive, for a recomp whose mods need more than unpacking (mkw-recomp's
// tools/mod/import.py writes a manifest of the game's own files under a mod's romfs/). It prints "done <folder> ..." or
// "error <code> <detail>" ("error variants" lists the archive's mods, tab-separated).
struct ModImporter {
    std::vector<std::string> program;        // candidates, relative to {install}: the first that is there runs
    std::vector<std::string> args;           // placeholders, and {archive} (or archive_args holds it)
    std::vector<std::string> archive_args;   // added with {archive}: the archive the tool reads itself
    // When set: an archive that is not a ZIP (RAR, 7z) is unpacked by Infinity, which reads them on every system, and
    // these are added in archive_args' place, {folder} the unpacked folder (the tool then needs no unrar or bsdtar)
    std::vector<std::string> folder_args;
    std::vector<std::string> name_args;      // added with {name} when the player named the mod
    std::vector<std::string> variant_args;   // added with {variant} when the archive holds several
    std::vector<std::string> formats;        // the archives it reads, by extension ("zip", "rar", "7z"); empty: zip
    // {<name>} in the arguments: an ini key's value, or `otherwise` when the file or the key is not there
    struct Value {
        std::string name, file, key, otherwise;
    };
    std::vector<Value> values;
};

// How a recomp's file names the mods it loads.
enum class ModListStyle {
    Value,  // a key's comma-separated value: "mods = a, b" (ini), mods = "a,b" (TOML)
    PerMod, // a line per mod: "a=1", "b=0"; a mod not there is off
    Lines,  // a folder per line, '#' comments, "-a" off; a mod not there is off, and with no file every folder loads
    Json,   // a JSON object with one of a mod's own under each folder's name: { "mods": { "a": { "enabled": true } } }; a mod not there is off
};

// The file of the enabled mods ("list" in the "mods" block).
struct ModListFile {
    std::string file;                        // placeholders, {mods} the mods folder ("" every folder loads)
    ModListStyle style = ModListStyle::Value;
    std::string section, key;                // Value: where in it; Json: the key of the object with the mods
    bool toml = false;                       // Value: a TOML file, the value quoted ("format": "toml", or a .toml file)
    bool empty_loads_all = false;            // Value: naming none loads every folder ("empty": "all")
    std::string none;                        // Value: what it says for no mod at all ("none"); "" the key left out
    std::string enabled = "enabled";         // Json: a mod's key that says whether it is on
    std::string order;                       // Json: the key of the folders' order, the last one winning ("" none)
    std::string copy;                        // Json: a second copy of the file, which is read when the first is damaged ("" none)
    std::map<std::string, std::string> origin; // Json: what of a mod's origin (info.json's names) it keeps, and under which of a mod's keys
};

// How the recomp loads the player's own mods (the Mods page): each one a folder in the game's mods folder
// (InstallFacts::ModsDir), loaded as its list says.
struct ModLoading {
    int gamebanana = 0;                      // the game's id on GameBanana (0: none, and no Get mods)
    std::vector<std::string> markers;        // a mod's folder has one of these at its top ("romfs", "plugin", "mod.json")
    std::string dir;                         // placeholders: the mods folder ("" the online mod's mods_dir)
    ModListFile list;
    std::vector<std::string> hidden;         // folders in it that are the game's own ("*" for any run of characters)
    std::vector<std::string> refused_files;  // files no mod installed here can have ("*.nro": the game needs more than the file for them)
    std::string changed_file;                // placeholders: a file made with every change, which the game looks for as it starts ("" none)
    std::optional<ModImporter> importer;     // null: the archive is unpacked into a folder of its own
};

// Where a recomp with players of its own keeps the one it plays as: the player's number is an ini key's value.
struct PlayerFolder {
    std::string file, key;                   // "{data}/mkw.ini", "player"
    std::string folder;                      // "{data}/profile/players/{player}", when it is there
    std::string first;                       // "{data}/profile": the first player's (the key empty), or a missing one
};

// A tab the game page shows before what it holds is ready, with a "coming soon" badge: its label is the text
// "game.tab.<id>".
struct SoonTab {
    std::string id, icon;
};

// How far its online play is ("stage"): coming soon (shown on Add a game, not installable, never announced), beta (playable,
// marked so: its online is still being made) or released. A word this launcher does not know is coming soon to it.
enum class GameStage { Soon, Beta, Released };

// How a game plays on the Infinity SDK ("sdk"): "infinity", by infinity.h in the game or its mod; "netplay", by netplay.h,
// its network a plugin the launcher hands it. Its rooms and servers are then the Beholder's, its friends are followed there,
// and the version it gives the SDK is that of what plays online: the online mod's, else the recomp's.
enum class Sdk { None, Infinity, Netplay };

// A sign-in of somebody else's service, in the player's browser, and the ticket its servers let a player in with (WebAccount.h).
struct WebSignIn {
    std::string page;          // opened in the browser, with {port} and {state}
    std::string account_page;  // the player's account there ("" none to open)
    std::string refresh;       // gives the next session for a refresh token
    std::string sign_out;      // ends the session ("" it is only forgotten here)
    std::string ticket;        // gives a ticket for the session
    std::string ticket_key;    // the ticket's key in that answer ("": the answer is the ticket, as a JSON text)
    std::string ticket_format; // "{account}|{name}|{expires}": where the player's name and the ticket's end are in it ("" unknown)
    std::string ticket_file;   // where the game reads it
    std::map<std::string, std::string> headers; // of each request
    bool operator==(const WebSignIn &) const = default;
};
// Where a game plays besides Infinity's servers ("other_servers"): one of its own settings picks.
struct OtherServers {
    struct Server {
        std::string value;    // the setting's, for it
        std::string name;     // "" for offline
        bool offline = false; // no server: the game does not go online
        std::map<std::string, std::string> env;         // the game's, while it is picked; {ticket_file}: sign_in's
        std::map<std::string, std::string> env_offline; // instead of env, without a ticket
        std::optional<WebSignIn> sign_in;               // null: the game needs none of the launcher's
    };
    std::string setting;  // its id, in the recomp's options
    std::string infinity; // its value for Infinity's servers
    std::string since;    // the recomp's first version with that setting ("" each one has it)
    std::vector<Server> list;
};
// How the game's players meet without a server ("connect"): one hosts, the others join at the address or code that one gives them.
// The start as always, with these over it; nothing of Infinity's servers or another's.
struct Connect {
    struct Way {
        std::vector<std::string> args;          // after the start's own; {address} what the player typed (join)
        std::map<std::string, std::string> env;
        std::string help;                       // what the player does next, in the game
    };
    std::optional<Way> host, join;
};
// A program of the game's own that the player can run from its page ("tasks"): an importer, a converter. What it prints is shown.
struct GameTask {
    struct Choice {
        std::string id, label;
        std::vector<std::string> args;          // after the task's; {file} the file picked
        bool file = false;                      // the player picks one first
        std::vector<std::string> extensions;    // of it
    };
    std::string id, label, help;
    std::vector<std::string> program;           // candidates, relative to {install}: the first this computer runs
    std::vector<std::string> args;
    std::map<std::string, std::string> env;
    std::vector<Choice> choices;                // which way, asked first (none: it just runs)
};
struct InfinityProfile {
    std::string id;                          // "mkw"
    bool held = false;                       // not out yet (no public package of it): the launcher does not offer it
    GameStage stage = GameStage::Released;
    std::string name;                        // "Mario Kart World"
    std::string short_name;                  // "MKW"
    std::string about;                       // what it is, in a sentence or two, for its announcement (its texts' "game.about"); "" none
    std::string credits;                     // who made the recomp, as they are named ("" the owner of its repo)
    std::string version;                     // the recomp's pinned version ("0.1.26")
    std::string server_game;                 // the network's id for it ("mkwmp")
    std::string recomp;                      // what it is installed as (ModOption::recomp; "": the library's own game)
    std::string folder;                      // the folder of the library a new install goes in ("": the game's id)
    // The whole recomp is an app of the network, its multiplayer built in: its files are those Infinity approved of that app
    // (ApprovedMods.h), as a mod's with ModSpec::app are.
    std::string app;
    std::string tile_seed;                   // the tile's gradient ("#0".."#7")
    std::map<std::string, std::string> group_icons; // the settings' categories' icons, by group id
    // Keys the recomp reads as text though their values look like numbers ("1.5"): a TOML config writes them quoted.
    std::vector<std::string> text_keys;
    std::vector<SoonTab> soon_tabs;          // in order, after the community's tabs
    bool track_records = false;              // the network keeps the best time on each of its tracks: a board of them
    bool mastery = false;                    // a fighting game's server keeps each player's mastery (points, games, wins) per fighter
    // A recomp whose online is its own (no mod): the file where it keeps the server chosen, its endpoint as a JSON
    // string ("{data}/infinity-server.json", MK8-online's), written before each start with the launcher's choice.
    std::string server_file;
    // Its lobbies are its players' own rooms, listed by the Beholder in use (RoomCommunity.h).
    struct Rooms {
        std::map<std::string, std::string> join; // set for one start to go straight into a room, {room} its code (empty: the game cannot)
        std::string records;                     // its records server, only while the Beholder's list does not say (GameRecords.h: RoomRecords)
    };
    std::optional<Rooms> rooms;              // a game on the SDK always has them
    Sdk sdk = Sdk::None;
    std::vector<std::string> copy_named_in;  // the files its setup writes the copy's place in: they follow a copy kept with the game when it moves
    bool reads_copy = false;                 // it reads the player's copy each time it runs: the copy must stay where its setup was told
    uint32_t accent = 0;                     // its colour, 0xFFRRGGBB, as the portal shows it (0: none)
    std::string repo;                        // the repo Infinity installs from (ours, or upstream when it loads mods)
    std::vector<std::string> accepted_repos; // installs from these run the mod as they are (repo included)
    std::vector<std::string> known_repos;    // installs from these are the game, but need the package swapped
    // Its recomp is the one an app's approved version names, by its files: no newer one installs by itself, whosever it is.
    bool fixed = false;
    bool fork = false;                       // the recomp is Infinity's own build, wherever its repo is ("channel": "fork"); else another author's
    // One the player added themselves (OwnGames.h): its folder is all there is of it. It has no release and nothing of the network.
    bool own = false;
    bool guided = false; // own: by its folder's recomplauncher.json, and started so; else as it starts without a launcher
    std::vector<Package> packages;
    SetupProtocol protocol = SetupProtocol::RecompLauncher;
    std::vector<std::string> prepare_args;   // added to prepare.args when Infinity runs it
    std::map<std::string, std::string> prepare_env; // and to its environment, {version} the recomp's being set up
    std::string start_in;                    // the folder the game starts in, placeholders ("{install}"; "" its program's own)
    std::vector<std::string> before_start_args; // start.program runs with these first, each time, and must end with 0
    // What takes Play straight into the game, past the recomp's own front end: arguments put before start.args ("--play")
    // and environment (MKW_START_SCREEN=skip). The Play button's caret, "Open <recomp>", starts without them (its
    // environment unset, whatever the manifest says): the recomp's own front end.
    struct DirectPlay {
        std::vector<std::string> args;
        std::map<std::string, std::string> env;
    } play;
    // The recomp's own front end, opened by the caret: another program of the install (its first found: Star Fox's
    // lanceur.exe, MTF's setup) started with args alone, or, with no program, the game's own started with these args
    // before start.args (GoldenEye's --ge_show_setup=true) and this environment (MKW's MKW_START_SCREEN=always). Then the
    // online mod's launch_args are left out: a recomp given one goes straight into the game. The mod is in the recomp's
    // own list of mods instead, so a game started from its front end is online too.
    struct FrontEnd {
        std::vector<std::string> program;
        std::vector<std::string> args;
        std::map<std::string, std::string> env;
    } front_end;
    // A launch adapter of the launcher's (LaunchAdapter.h), by id: the recomp's additional setup that starts the game
    // straight into online play when the recomp's own launcher does that only from its window. "" none.
    std::string launch_adapter;
    std::optional<OtherServers> other_servers; // null: it plays on Infinity's alone
    std::optional<Connect> connect;          // null: its players meet on a server
    std::vector<GameTask> tasks;
    std::vector<std::string> proof;          // files every install of it has, relative to {install}
    std::string version_file;                // relative to {install}: holds the recomp's version ("" unknown)
    std::optional<ModSpec> mod;
    // The online mod's own options ("online_options": its settings file, categories and settings, written as a
    // recomplauncher.json writes them; a device setting is Infinity's). Null: none to show.
    std::optional<RecompManifest> online_options;
    // Options of the recomp's that its recomplauncher.json has no way to say ("options", written as that file writes them):
    // those in a "word" file. They are with the recomp's own. Null: none.
    std::optional<RecompManifest> options;
    // The keys and controller buttons the player can choose ("key_bindings"): a category of the recomp's options. Null: none.
    std::optional<RecompManifest> key_bindings;
    std::optional<ModLoading> mods;          // the player's own mods (null: the recomp loads none)
    std::vector<SettingDefault> setting_defaults;
    std::optional<PlayerFolder> player_folder; // {player_folder} in its paths (null: it has no players)
    std::vector<InstallLayout> layouts;      // besides the manifest's own (proof, prepare.done, version_file)
    // Where else than {install}/recompdata this game's {data} can be, placeholders: where the recomp keeps it when it is
    // started by hand, or in its portable build. One a file of the install names ({ini:...}, {json:...}) is the recomp's
    // own record, and is used; another is used when the player's saves or a finished setup are in it (FindData).
    std::vector<std::string> data_places;
    // The variable that makes the recomp use a folder whatever its own record says: set when the player chose one in
    // the launcher that is not the recorded one ("MKW_GAME_DIR"; "" none, RECOMPLAUNCHER_DATA is enough).
    std::string data_env;
    std::optional<InPlaceSetup> in_place;    // the copy may stay where it is (null: always copied, or never needed)
    std::optional<NspCopy> nsp_copy;         // the copy may be given as NSP files (null: only what its setup takes)
    std::optional<NupCopy> nup_copy;         // the .nup files its setup wants (null: they are given as the player has them)
    uint64_t disk_bytes = 0;                 // free space the setup needs
    uint64_t memory_bytes = 0;               // RAM the game needs to run well
    int setup_minutes = 0;                   // about how long the first build takes (0 unknown)
    int update_minutes = 0;                  // about how long an update's setup takes when it builds only the recomp's own part (0: a build as the first)
    bool update_rebuilds = true;             // another release of the recomp needs its setup run again (its code is built from the copy)

    const Package *PackageFor(Platform p) const;
    // The app whose approved files it plays online with: its mod's, or its own ("" neither is one).
    std::string App() const;
    // Where the game's mods go, placeholders: the "mods" block's dir, else the online mod's mods_dir, else {data}/mods.
    std::string ModsDir() const;
};

std::optional<InfinityProfile> ParseInfinityProfile(std::string_view json, std::string *error);

// Whose project a game is: its authors, and their repository ("owner/name"). Infinity's own build of one credits the
// project it was made from, the first of its known repos.
struct Credit {
    std::string authors, repo;
};
Credit CreditOf(const InfinityProfile &profile);

struct GameDescriptor {
    InfinityProfile infinity;
    RecompManifest manifest;                 // the built-in copy; an install's own recomplauncher.json wins over it
    std::string manifest_json;               // that copy as written (put in a folder Infinity's build was unpacked into)

    // It keeps something in {data} (else that folder is never made, nor offered to the player).
    bool UsesData() const { return manifest_json.find("{data}") != std::string::npos; }
    const std::string &Id() const { return infinity.id; }
    const std::string &Name() const { return infinity.name; }
};

} // namespace infinity::core::games
