#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct yyjson_val;

namespace infinity::core::games {

// A recomp's recomplauncher.json (Recomp Launcher's manifest, format 1: https://recomplauncher.com/schema/recomplauncher.json),
// the part the launcher uses. The same file a recomp ships at the root of its release, so a game Recomp Launcher can
// install, Infinity can too, and a folder either launcher set up opens in the other.
//
// Placeholders, as Recomp Launcher has them: {install} the recomp's folder, {data} = {install}/recompdata (its saves,
// settings and builds), {input:<id>} the file or folder the player picked.

using Values = std::map<std::string, std::string>; // key ("Section/Key" for an ini section) -> value

struct ManifestInput {
    std::string id;                   // "game"
    std::string label;
    std::string help;
    std::string role = "game";        // game | disc | dlc | update | key | runtime | other
    bool optional = false;
    std::vector<std::string> extensions; // files accepted ("nup", "nx")
    bool folder = false;              // a folder is accepted
    bool file = false;                // a file is accepted (of the extensions; none listed: any file, e.g. an Xbox package)
    std::string check_file;           // check.file: a file the copy (a folder) holds ("exefs/main")
    std::string shared;               // the same file for every game that names it ("switch.prod-keys")
};

// The files the player gave the setup besides their copy of the game, by input id ("update", "prod_keys").
using InputPaths = std::map<std::string, std::filesystem::path>;

struct ManifestCommand {
    std::vector<std::string> program; // candidates, relative to {install}: the first that exists
    std::vector<std::string> args;
    Values env;
};

// A tick before the setup runs ("options"): it adds its arguments when it is on. One with a license is the player's to
// accept, so it starts off and the launcher asks.
struct ManifestOption {
    std::string id, label, note;
    std::vector<std::string> args;
    std::vector<std::string> os;      // "windows", "linux": only there (none: everywhere)
    std::string license, license_url; // what accepting it accepts, and where it is read ("": no license)
    bool on = true;                   // how it starts
    bool required = false;            // no setup without it

    bool Asked() const { return !license.empty() || (required && !on); }
    bool Extra() const { return license.empty() && !required; } // the player's to have or not: a switch, which starts as on says // the player says; else it is as it starts
    bool For(std::string_view system) const;
};

struct ManifestPrepare : ManifestCommand {
    std::vector<ManifestOption> options;
    std::string label;
    std::vector<std::string> done;    // files that exist once it finished
    bool keeps_copy = false;          // a rebuild needs no copy (args with {input:game} are left out then)
};

struct ManifestConfig {
    std::string id = "main";
    std::string format;               // ini | toml | json
    std::vector<std::string> files;   // candidate paths: the first that exists, else the first
    Values ensure, always, created;   // "new" in the file
    std::string game_path;            // the key told where the player's copy is, before every start ("" none)
};

struct ManifestChoice {
    std::string label;
    Values set;
    std::vector<std::string> args;
};

struct ManifestSlider {
    std::string key;
    double min = 0, max = 100, step = 0; // step 0: a hundredth of the range
    std::string format = "%g";
};

// Infinity's: a setting whose value is one of the computer's devices, by the id the game's mod stores ("" the system's
// default, or the first camera). The launcher lists the devices and tests them (a microphone's level, a camera's picture).
struct ManifestDevice {
    std::string kind;   // "microphone", "speaker" or "camera"
    std::string key;    // where the id goes ("voice_input")
    std::string volume; // microphone, speaker: the slider's key of its volume, 1..its max ("voice_in_gain"); "" none
    std::string mirror; // camera: the key of its mirror switch ("camera_mirror"); "" none
};

// Which of a controller's face buttons is A: the right one, as Nintendo's, or the bottom one, as Xbox's.
enum class PadLayout { EastAccepts, SouthAccepts };

// Infinity's: an action of the game whose keys and controller button the player chooses ("key_bindings" in
// infinity.json; KeyBindings has the names and the rules).
struct ManifestBind {
    std::string key;                  // where its line goes ("input/bind_a")
    std::string section;              // the heading it is under ("Buttons")
    std::vector<std::string> keys;    // its default keys
    bool pad = false;                 // a controller button can be chosen for it
    std::array<std::vector<std::string>, 2> pads; // its default ones, by PadLayout
    std::string stick;                // the controller's stick that always does it: "left", "right"; "" none
    std::vector<std::string> refuses; // keys it cannot have
};

struct ManifestSetting {
    std::string id, label, help;
    std::string in = "main";          // a config id, or "args"
    std::vector<ManifestChoice> choices;
    std::optional<ManifestSlider> slider;
    std::optional<ManifestDevice> device; // Infinity's (online options): neither choices nor a slider
    std::optional<ManifestBind> bind;     // Infinity's: an action's keys and button, nothing else
    Values defaults, when;
    std::string group;
    bool advanced = false;
};

// A category of settings: its name (a setting's "group") and the icon beside it. The manifest's order is the page's.
// A category of the settings: its id is the name its settings give in "group" (Recomp Launcher's schema: id and
// advanced only). The icon is Infinity's (its game profile's group_icons).
struct ManifestGroup {
    std::string name, icon;
    bool advanced = false; // hidden as a whole until advanced options are shown
};

// Something the player can have done with the game ("actions"): a folder opened, the only kind read here.
struct ManifestAction {
    std::string id, label;
    std::string open; // the folder, by its name in "folders"
};

struct RecompManifest {
    std::string name;                 // "Mario Kart World Recompiled"
    std::string repo;                 // "adriadam10/mkw-recomp"
    std::vector<ManifestInput> inputs;
    ManifestCommand start;
    std::optional<ManifestPrepare> prepare;
    std::vector<ManifestConfig> config;
    std::vector<ManifestSetting> settings;
    std::vector<ManifestGroup> groups; // optional: Infinity's, for the settings' categories
    std::string pad_layout_key;        // Infinity's: the key of the controller's layout, for the bindings ("input/pad_layout")
    std::map<std::string, std::vector<std::string>> folders; // "logs" -> paths
    std::vector<ManifestAction> actions;
    std::map<std::string, std::string> exit_codes;            // "71" -> message, or "ok"
    std::vector<std::string> saves;

    const ManifestInput *Input(std::string_view id) const;
    const ManifestConfig *Config(std::string_view id) const;
};

// nullopt with error set when the text is not a format 1 manifest. Keys the launcher does not use are ignored.
std::optional<RecompManifest> ParseRecompManifest(std::string_view json, std::string *error);
// Whether the path is there and what the input takes: a file, or a folder.
bool Fits(const ManifestInput &input, const std::filesystem::path &path);
// The first of the setup's files besides the player's copy ("game") that was not given and is needed, or that was given
// and does not fit; null when the setup has them all.
const ManifestInput *MissingInput(const RecompManifest &manifest, const InputPaths &given);
// The ids of the player's files a text names ({input:<id>}).
std::vector<std::string> InputsNamed(std::string_view text);
// The files the game itself reads each time it starts, by the inputs of its manifest: named in its start, or written in its
// settings file (game_path).
std::vector<const ManifestInput *> InputsReadAtStart(const RecompManifest &manifest);
// The "config", "settings" and "groups" of a JSON object written as a recomplauncher.json has them (infinity.json's
// "online_options": the online mod's own options), into a manifest that has only those.
RecompManifest ReadManifestOptions(yyjson_val *object);
// infinity.json's "key_bindings" as a manifest's category of settings. They are not in recomplauncher.json: Recomp Launcher
// reads that file too, and its schema has no such setting.
RecompManifest ReadKeyBindings(yyjson_val *object);
// Adds options of Infinity's to a game's manifest: their category, their settings and the files these are in.
void AddOptions(RecompManifest &manifest, const RecompManifest &options);

// An install's own manifest (upstream's, or one a package shipped) with Infinity's settings: Infinity's copy lists every
// option the recomp's own menu has, in its categories, so its settings and categories are shown; a config they write that
// the install's manifest does not have comes with them (one it has stays: its files are where that build keeps them).
// The rest (the program, the version, how it starts) stays the install's own. Without settings of Infinity's, nothing changes.
void AdoptSettings(RecompManifest &own, const RecompManifest &ours);
// Each category without an icon takes Infinity's for it.
void GiveGroupIcons(RecompManifest &manifest, const std::map<std::string, std::string> &icons);

} // namespace infinity::core::games
