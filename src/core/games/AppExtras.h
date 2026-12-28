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

// A file of a repository's latest release: the one whose name has `name` in it. Which release that is is found when it is
// downloaded, and nothing of it is checked: these programs change often, and update themselves.
struct ListedFile {
    std::optional<Platform> system; // none: for any
    std::string repo, name;
    bool program = false; // to be started: itself, or the .exe or .AppImage in it (an archive); else only shown in its folder
};
const ListedFile *FileFor(const std::vector<ListedFile> &files, Platform system); // null: none for that computer

// A companion of the mod: a program for each system, or a page.
struct AppTool {
    std::string id, name, about;
    std::string icon; // of the names both sides know ("phone"); any other is the page's to draw as a tool
    std::string url;  // https; "": it is `files`
    std::vector<ListedFile> files;
};

struct AppExtras {
    std::string app;
    bool on_switch = false;                 // patched there by Infinity's own app
    std::vector<ListedFile> on_ps5;         // the program that puts the game on a PlayStation 5, for each system; empty: not there
    std::vector<AppTool> tools;
    bool CrossPlay() const { return on_switch || !on_ps5.empty(); }
    std::vector<AppTool> ToolsFor(Platform system) const; // the pages, and what there is a file for on that computer
};

using ExtrasByApp = std::map<std::string, AppExtras, std::less<>>;

// Either list's text. What this launcher does not know (a platform, a system, a field) is left out one by one. Nothing: no such list.
std::optional<ExtrasByApp> ParseExtras(std::string_view json);

} // namespace infinity::core::games