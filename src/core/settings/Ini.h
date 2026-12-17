#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <vector>
#include <string>
#include <string_view>

namespace infinity::core::settings {

// One change to a key = value file (a recomp's mkw.ini, a mod's mod-settings/<mod>.ini): every other line kept as it
// is, comments and order included.
struct IniChange {
    std::string section;        // where a new key goes ("ui" makes or finds [ui]); "" the top, before any section
    std::string key, value;     // value "" removes the key
    bool only_if_absent = false; // a default: the player's own value (even an empty one) wins
};

// The text with the changes made. A key is found in any section (these files' sections only group); a new one goes at
// the end of its section. Pure.
std::string EditIni(std::string_view text, const std::vector<IniChange> &changes);
// The file edited and written whole (a temporary file renamed into place); made, its folder too, when missing.
// Nothing written when nothing changes. false when it could not be read or written.
bool EditIniFile(const std::filesystem::path &file, const std::vector<IniChange> &changes);
// A key's value in the text (the first one), or nothing.
std::optional<std::string> IniValue(std::string_view text, std::string_view key);

} // namespace infinity::core::settings
