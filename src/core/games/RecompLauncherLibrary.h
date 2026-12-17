#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace infinity::core::games {

// A game Recomp Launcher installed, as its library.json says (read only: that file is Recomp Launcher's own).
struct RecompLauncherEntry {
    std::string id;           // its key in "installed"
    std::string name;
    std::string repo;         // "adriadam10/mkw-recomp"
    std::string tag;          // "v0.1.26"
    std::string version;
    std::filesystem::path path; // {install}
    std::string exe;          // relative to path
    bool set_up = false;      // its prepare finished
    bool auto_update = false; // Recomp Launcher may replace its files by itself
    bool pinned = false;
};

// Where Recomp Launcher keeps library.json on this computer (the default place; a portable copy is not looked for).
std::filesystem::path RecompLauncherDataDir();

// The entries of a library.json; empty when the text is not one. Tolerant: unknown or missing fields are left empty.
std::vector<RecompLauncherEntry> ParseRecompLauncherLibrary(std::string_view json);

// Reads <data dir>/library.json; empty when Recomp Launcher is not installed.
std::vector<RecompLauncherEntry> ReadRecompLauncherLibrary(const std::filesystem::path &data_dir = RecompLauncherDataDir());

} // namespace infinity::core::games
