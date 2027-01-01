#pragma once

#include <filesystem>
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

struct InstallFacts;

// A file of a repository's latest release: the one whose name has `name` in it. Which release that is is found when it is
// downloaded, and nothing of it is checked: these programs change often, and update themselves. Or a program that came with the
// game: `name` is then its path in the recomp's folder or the mod's, with "/" between its parts, and there is no repository.
struct ListedFile {
    enum class In { Release, Recomp, Mod };
    std::optional<Platform> system; // none: for any
    std::string repo, name;
    In in = In::Release;
    bool program = false; // to be started: itself, or the .exe or .AppImage in it (an archive); else only shown in its folder
};
const ListedFile *FileFor(const std::vector<ListedFile> &files, Platform system); // null: none for that computer
// Where a program that came with the game is in this install; "" when it is not there (yet).
std::filesystem::path InsideOf(const InstallFacts &facts, const ListedFile &file);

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
    bool switch_apart = false;              // patched on the Switch too, its players only meeting each other
    bool CrossPlay() const { return on_switch || !on_ps5.empty(); }
    bool Consoles() const { return CrossPlay() || switch_apart; }
    std::vector<AppTool> ToolsFor(Platform system) const; // the pages, and what there is a file for on that computer
};

using ExtrasByApp = std::map<std::string, AppExtras, std::less<>>;

// Either list's text. What this launcher does not know (a platform, a system, a field) is left out one by one. Nothing: no such list.
std::optional<ExtrasByApp> ParseExtras(std::string_view json);

} // namespace infinity::core::games