#include "core/games/Uninstall.h"

#include <algorithm>
#include <system_error>

#include "core/log/Log.h"
#include "core/platform/Paths.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace log = core::log;

namespace {

fs::path Normal(const fs::path &p) {
    std::error_code ec;
    fs::path a = fs::absolute(p, ec);
    if (ec) a = p;
    return a.lexically_normal();
}

bool IsUnc(const fs::path &p) {
    const std::string s = platform::ToUtf8(p);
    return s.size() > 2 && (s[0] == '\\' || s[0] == '/') && (s[1] == '\\' || s[1] == '/');
}

} // namespace

bool PathGuarded(const fs::path &path, const std::vector<fs::path> &guarded) {
    if (path.empty()) return true;
    const fs::path p = Normal(path);
    size_t depth = 0;
    for (const fs::path &part : p.relative_path())
        if (!part.empty()) ++depth;
    if (depth == 0 || (IsUnc(p) && depth < 2)) return true; // a drive, or a share
    if (std::any_of(guarded.begin(), guarded.end(), [&](const fs::path &g) { return PathWithin(g, p); })) return true;
#if !defined(_WIN32)
    // the same by real paths: a folder reached through a link is the folder it names (/home is a link to /var/home on
    // Fedora Atomic and Bazzite; a link to the SD card, to the home folder)
    auto real = [](const fs::path &x) {
        std::error_code ec;
        fs::path r = fs::weakly_canonical(Normal(x), ec);
        return ec ? Normal(x) : r;
    };
    const fs::path rp = real(p);
    if (rp == rp.root_path()) return true;
    return std::any_of(guarded.begin(), guarded.end(), [&](const fs::path &g) { return PathWithin(real(g), rp); });
#else
    return false;
#endif
}

bool PathOnNetwork(const fs::path &path) {
    if (IsUnc(path)) return true;
#if defined(_WIN32)
    const std::wstring root = Normal(path).root_path().native();
    if (!root.empty() && GetDriveTypeW(root.c_str()) == DRIVE_REMOTE) return true;
#endif
    return false;
}

std::vector<fs::path> GuardedFolders(const fs::path &launcher_data, const fs::path &recomplauncher_data) {
    std::vector<fs::path> out;
    auto add = [&](const fs::path &p) {
        if (!p.empty()) out.push_back(Normal(p));
    };
    const Placeholders places(fs::path("."));
    for (const char *known : {"{home}", "{appdata}", "{local}", "{config}", "{documents}"}) {
        const std::string value = places.Expand(known);
        if (!value.empty() && value != known) add(platform::FromUtf8(value));
    }
    const fs::path home = platform::FromUtf8(places.Expand("{home}"));
    if (!home.empty()) {
        for (const char *sub : {"Desktop", "Downloads", "Games", "Music", "Pictures", "Videos"}) add(home / sub);
    }
    for (const char *env : {"ProgramFiles", "ProgramFiles(x86)", "ProgramData", "SystemRoot", "PUBLIC"}) add(platform::EnvPath(env));
    add(launcher_data);
    add(recomplauncher_data);
    add(GameLibrary::DefaultInstallDir("game").parent_path());
    return out;
}

UninstallPreview PreviewUninstall(const LibraryGame &game, bool recomplauncher, const std::vector<fs::path> &guarded) {
    UninstallPreview p;
    p.install = Normal(game.entry.install);
    p.owner = recomplauncher ? LibraryEntry::Origin::RecompLauncher : game.entry.origin;
    std::error_code ec;

    if (game.entry.copy.empty()) {
        p.copy_blocker = "unknown";
    } else {
        p.copy = Normal(game.entry.copy);
        p.copy_on_network = PathOnNetwork(p.copy);
        // a share is not asked whether it is there (an absent computer takes long to answer): the removal will say
        if (!p.copy_on_network && !fs::exists(p.copy, ec)) p.copy_blocker = "missing";
        else if (PathWithin(p.copy, p.install / "game-files")) p.copy_blocker = "kept"; // the launcher's own, in the game's folder
        else if (PathGuarded(p.copy, guarded) || PathWithin(p.install, p.copy)) p.copy_blocker = "unsafe";
    }

    if (!game.facts.game || (game.facts.Manifest().saves.empty() && game.facts.game->manifest.saves.empty())) {
        p.saves_blocker = "unknown";
    } else {
        p.saves = FindSaves(game.facts);
        if (p.saves.empty()) p.saves_blocker = "none";
        for (const fs::path &s : p.saves)
            if (PathGuarded(s, guarded) || PathWithin(p.install, s)) p.saves_blocker = "unsafe";
    }
    return p;
}

UninstallPlan PlanUninstall(const UninstallPreview &preview, const UninstallChoices &choices, const std::vector<fs::path> &guarded) {
    UninstallPlan plan;
    if (!preview.blocker.empty()) return plan;
    plan.hide = preview.owner == LibraryEntry::Origin::RecompLauncher;
    const bool take_install = preview.owner == LibraryEntry::Origin::Infinity || choices.foreign_install;
    if (take_install && !preview.install.empty() && !PathGuarded(preview.install, guarded)) plan.install = preview.install;

    const bool remove_saves = choices.saves && preview.saves_blocker.empty();
    for (const fs::path &s : preview.saves) {
        const bool inside = !plan.install.empty() && PathWithin(s, plan.install);
        if (inside && !remove_saves) plan.keep.push_back(s);
        else if (!inside && remove_saves && !PathGuarded(s, guarded)) plan.remove.push_back(s);
    }
    if (choices.copy && preview.copy_blocker.empty() && !preview.copy.empty() && !PathGuarded(preview.copy, guarded) &&
        !PathWithin(preview.install, preview.copy))
        plan.remove.push_back(preview.copy);
    return plan;
}

bool CarryOut(const UninstallPlan &plan, std::string *error) {
    system::TreeFailures failed;
    if (!plan.install.empty()) system::RemoveTree(plan.install, plan.keep, failed);
    for (const fs::path &p : plan.remove) system::RemoveTree(p, {}, failed);
    for (const auto &[path, ec] : failed) log::Warning("uninstall: {} not removed: {}", platform::ToUtf8(path), ec.message());
    if (!failed.empty() && error) *error = platform::ToUtf8(failed.front().first) + ": " + failed.front().second.message();
    return failed.empty();
}

} // namespace infinity::core::games
