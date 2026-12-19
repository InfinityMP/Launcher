#pragma once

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

struct ManifestPrepare : ManifestCommand {
    std::string label;
    std::vector<std::string> done;    // files that exist once it finished
    bool keeps_copy = false;          // a rebuild needs no copy (args with {input:game} are left out then)
};

struct ManifestConfig {
    std::string id = "main";
    std::string format;               // ini | toml | json
    std::vector<std::string> files;   // candidate paths: the first that exists, else the first
    Values ensure, always, created;   // "new" in the file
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

struct ManifestSetting {
    std::string id, label, help;
    std::string in = "main";          // a config id, or "args"
    std::vector<ManifestChoice> choices;
    std::optional<ManifestSlider> slider;
    std::optional<ManifestDevice> device; // Infinity's (online options): neither choices nor a slider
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

struct RecompManifest {
    std::string name;                 // "Mario Kart World Recompiled"
    std::string repo;                 // "adriadam10/mkw-recomp"
    std::vector<ManifestInput> inputs;
    ManifestCommand start;
    std::optional<ManifestPrepare> prepare;
    std::vector<ManifestConfig> config;
    std::vector<ManifestSetting> settings;
    std::vector<ManifestGroup> groups; // optional: Infinity's, for the settings' categories
    std::map<std::string, std::vector<std::string>> folders; // "logs" -> paths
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
// The "config", "settings" and "groups" of a JSON object written as a recomplauncher.json has them (infinity.json's
// "online_options": the online mod's own options), into a manifest that has only those.
RecompManifest ReadManifestOptions(yyjson_val *object);

// An install's own manifest (upstream's, or one a package shipped) with Infinity's settings: Infinity's copy lists every
// option the recomp's own menu has, in its categories, so its settings and categories are shown; a config they write that
// the install's manifest does not have comes with them (one it has stays: its files are where that build keeps them).
// The rest (the program, the version, how it starts) stays the install's own. Without settings of Infinity's, nothing changes.
void AdoptSettings(RecompManifest &own, const RecompManifest &ours);
// Each category without an icon takes Infinity's for it.
void GiveGroupIcons(RecompManifest &manifest, const std::map<std::string, std::string> &icons);

} // namespace infinity::core::games
