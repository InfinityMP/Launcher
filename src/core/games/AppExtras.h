#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/games/GameDescriptor.h"

namespace infinity::core::games {

// What an app has besides the game on this computer: the consoles its players meet, and the tools its developer lists with it.
// From the Identity Provider (GET /identity/v1/extras); one without that list yet has the Switch's alone
// (GET /identity/v1/crossplay/switch), read here too.

// The program that puts the game on a PlayStation 5, for one kind of computer: an exact file, by its SHA-256.
struct ConsoleProgram {
    Platform system = Platform::WindowsX64;
    ReleaseAsset file;
};

// A companion of the mod: a file of one of its releases, or a page. The file is taken as the developer lists it, not checked.
struct AppTool {
    std::string id, name, about;
    std::string icon; // of the names both sides know ("phone"); any other is the page's to draw as a tool
    std::string url;  // https; "": it is `file`
    ReleaseAsset file;
};

struct AppExtras {
    std::string app;
    bool on_switch = false;                 // patched there by Infinity's own app
    std::vector<ConsoleProgram> on_ps5;     // empty: not there
    std::vector<AppTool> tools;
    bool CrossPlay() const { return on_switch || !on_ps5.empty(); }
    const ReleaseAsset *Ps5Program(Platform system) const; // null: none for that computer
};

using ExtrasByApp = std::map<std::string, AppExtras, std::less<>>;

// Either list's text. What this launcher does not know (a platform, a system, a field) is left out one by one. Nothing: no such list.
std::optional<ExtrasByApp> ParseExtras(std::string_view json);

} // namespace infinity::core::games