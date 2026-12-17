#pragma once

#include <string>
#include <vector>

namespace infinity::core::games {

// One option of a Choice row: the value written to the config file and what the player reads.
struct SettingOption {
    std::string value;
    std::string label;
};

// One setting of a recomp, as its own config file names it. The launcher draws every game's settings page from
// these, the same way for every game.
struct SettingRow {
    enum class Kind { Toggle, Choice, Range, Text };
    std::string key;            // the config key ("FULLSCREEN"), without the env prefix
    std::string label;
    std::string description;    // a caption under the row ("" none)
    Kind kind = Kind::Toggle;
    std::string default_value;  // as the file would hold it; "" = the recomp's own default (key left out)
    std::vector<SettingOption> options; // Choice
    double min = 0, max = 100, step = 1; // Range
    std::string unit;                    // Range: "%", "ms", "x"
    std::string on_value = "1", off_value = "0"; // Toggle: what the file holds for each
    std::string visible_when;   // "KEY=value" or "KEY!=value"; "" always shown
    bool restart = false;       // takes effect at the next start of the game only
};

struct SettingsSection {
    std::string title;          // "" none
    std::vector<SettingRow> rows;
};

struct SettingsPage {
    std::string id;             // "graphics"
    std::string title;          // "Graphics"
    std::string icon;           // a kit icon name
    std::vector<SettingsSection> sections;
};

struct SettingsSchema {
    std::vector<SettingsPage> pages;
    bool Empty() const { return pages.empty(); }
    // The row of a key, or null.
    const SettingRow *Find(const std::string &key) const;
};

} // namespace infinity::core::games
