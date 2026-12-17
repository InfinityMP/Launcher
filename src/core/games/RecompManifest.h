#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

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
    std::string check_file;           // check.file: a file the copy (a folder) holds ("exefs/main")
};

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

struct ManifestSetting {
    std::string id, label, help;
    std::string in = "main";          // a config id, or "args"
    std::vector<ManifestChoice> choices;
    std::optional<ManifestSlider> slider;
    Values defaults, when;
    std::string group;
    bool advanced = false;
};

// A category of settings: its name (a setting's "group") and the icon beside it. The manifest's order is the page's.
struct ManifestGroup {
    std::string name, icon;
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

// An install's own manifest without Infinity's settings categories (upstream's, or one a package shipped): each setting
// without a group takes the one Infinity's copy gives the same setting, and the categories' order and icons too.
void AdoptGroups(RecompManifest &own, const RecompManifest &ours);

} // namespace infinity::core::games
