#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/config/IniFile.h"
#include "core/games/InstallInspector.h"
#include "core/games/KeyBindings.h"

namespace infinity::core::games {

// A recomp's options as its manifest lists them, read from and written to its own settings file: the standard
// settings page of every game. Only the keys the player changes are written; the rest of the file is kept.
//
// A key is "Key", or "Section/Key" for an ini section. A setting's value is the choice whose "set" values the file
// has (with the setting's "defaults" for keys the file does not have yet); none matching: a value set elsewhere
// (in the game's own menu), shown as it is.
struct SettingView {
    const ManifestSetting *setting = nullptr;
    int choice = -1;              // choices: the one in the file; -1 none matches
    std::optional<double> number; // slider: the value in the file (or its default)
    std::string raw;              // slider, device: the text in the file ("" for a device: the system's default)
    bool enabled = true;          // its "when" holds
    bool changed = false;         // differs from what the recomp would use on its own (its defaults)
};

class GameSettings {
  public:
    // nullopt with error set when the settings file cannot be read.
    static std::optional<GameSettings> Load(const InstallFacts &facts, std::string *error);
    // Options other than the recomp's (the online mod's: InfinityProfile::online_options), in the files they name through
    // these placeholders. The manifest must outlive the settings.
    static std::optional<GameSettings> Load(const RecompManifest &options, const Placeholders &places,
                                            std::vector<std::string> text_keys, std::string *error);

    std::vector<SettingView> Views() const;
    // A key's value in the files, else a setting's default for it (what the game would use); nullopt when neither has it.
    std::optional<std::string> KeyValue(const std::string &key) const { return Value(key); }
    // The categories of the settings shown, in order: the ones without a group first (name ""), then those the manifest
    // lists in its "groups" (with their icon), then any other group as the settings first name it.
    std::vector<ManifestGroup> Groups() const;
    void Choose(const std::string &setting_id, int choice);
    void Slide(const std::string &setting_id, double value);
    // A device setting's device, by its id ("": the system's default, the key removed).
    void PickDevice(const std::string &setting_id, const std::string &device_id);
    // The game's keys and controller buttons, as the file has them (empty for a game that lets none be chosen). The edits
    // are KeyBindings' own, written as the lines they change; each answers with the action that lost the key or button.
    const KeyBindings &Bindings() const { return bindings_; }
    std::string BindKey(const std::string &setting_id, size_t slot, const std::string &key);
    std::string BindPad(const std::string &setting_id, PadLayout layout, const std::string &pad);
    void ResetBindings();
    // The controller's layout the game uses: the one its settings name, else (automatic) the controller's own.
    PadLayout LayoutInUse(PadLayout controllers) const;
    // Back to the recomp's own values (the setting's defaults; keys without one are removed from the file).
    void Reset(const std::string &setting_id);
    bool Dirty() const { return dirty_; }
    bool Save(std::string *error);

    const std::filesystem::path &File() const { return file_; }

  private:
    struct Config {
        const ManifestConfig *spec = nullptr;
        std::filesystem::path file;
        config::IniFile ini;
        bool existed = false;
        bool dirty = false;
    };
    Config *ConfigFor(const ManifestSetting &s);
    const Config *ConfigFor(const ManifestSetting &s) const;
    std::optional<std::string> Value(const ManifestSetting &s, const std::string &key) const;
    std::optional<std::string> Value(const std::string &key) const; // in any setting's config (for "when")
    void Write(const ManifestSetting &s, const std::string &key, const std::string &value);
    void Remove(const ManifestSetting &s, const std::string &key);
    std::string EditBindings(const std::function<std::string(KeyBindings &)> &edit);
    const ManifestSetting *Find(const std::string &id) const;

    const RecompManifest *manifest_ = nullptr;
    std::vector<std::string> text_keys_; // the game's keys written as text
    std::vector<Config> configs_;
    KeyBindings bindings_{RecompManifest{}};
    std::filesystem::path file_;
    bool dirty_ = false;
};

// Whether the launcher has something of the manifest's settings to show: one kept in a file it can edit.
bool HasSettings(const RecompManifest &manifest);

// What Recomp Launcher writes before each start: a missing file gets the manifest's "new" values, "ensure" values the
// file lacks are added, and "always" values and the player's copy (game_path) are written. false with error set on a disk error.
bool ApplyConfigRules(const InstallFacts &facts, std::string *error);

// "Section/Key" -> {"Section", "Key"}; "Key" -> {"", "Key"}.
std::pair<std::string, std::string> SplitKey(const std::string &key);

} // namespace infinity::core::games
