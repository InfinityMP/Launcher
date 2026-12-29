#include "core/games/Uninstall.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <sstream>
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

std::string NetworkMountType(const std::string &path, std::string_view mounts) {
    // the mount table escapes a space, a tab, a newline and a backslash in a point as \040 \011 \012 \134
    auto unescape = [](std::string_view s) {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
            auto digit = [&](size_t k) { return k < s.size() && s[k] >= '0' && s[k] <= '7'; };
            if (s[i] == '\\' && digit(i + 1) && digit(i + 2) && digit(i + 3)) {
                out += static_cast<char>((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
                i += 3;
            } else {
                out += s[i];
            }
        }
        return out;
    };
    static const std::string_view network[] = {"cifs", "smb3", "smbfs", "nfs", "nfs4", "fuse.kio-fuse", "fuse.gvfsd-fuse", "fuse.sshfs", "fuse.rclone", "afs"};
    std::string best_point, best_type;
    size_t start = 0;
    while (start < mounts.size()) {
        size_t end = mounts.find('\n', start);
        if (end == std::string_view::npos) end = mounts.size();
        const std::string_view line = mounts.substr(start, end - start);
        start = end + 1;
        const size_t a = line.find(' ');
        const size_t b = a == std::string_view::npos ? a : line.find(' ', a + 1);
        const size_t c = b == std::string_view::npos ? b : line.find(' ', b + 1);
        if (b == std::string_view::npos) continue;
        const std::string point = unescape(line.substr(a + 1, b - a - 1));
        const std::string type(line.substr(b + 1, c == std::string_view::npos ? std::string_view::npos : c - b - 1));
        const bool holds = point == "/" || path == point || (path.size() > point.size() && path.compare(0, point.size(), point) == 0 && path[point.size()] == '/');
        if (holds && point.size() >= best_point.size()) best_point = point, best_type = type;
    }
    return std::find(std::begin(network), std::end(network), best_type) != std::end(network) ? best_type : std::string();
}

bool PathOnNetwork(const fs::path &path) {
    if (IsUnc(path)) return true;
#if defined(_WIN32)
    const std::wstring root = Normal(path).root_path().native();
    if (!root.empty() && GetDriveTypeW(root.c_str()) == DRIVE_REMOTE) return true;
    return false;
#else
    std::ifstream in("/proc/self/mounts", std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return !NetworkMountType(platform::ToUtf8(Normal(path)), text.str()).empty();
#endif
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

    const auto blocker = [&](const std::vector<fs::path> &files) {
        const bool unsafe = std::any_of(files.begin(), files.end(), [&](const fs::path &f) { return PathGuarded(f, guarded) || PathWithin(p.install, f); });
        return files.empty() ? "none" : unsafe ? "unsafe" : "";
    };
    if (!game.facts.game || (game.facts.Manifest().config.empty() && game.facts.game->manifest.config.empty())) {
        p.settings_blocker = "unknown";
    } else {
        p.settings = FindSettings(game.facts);
        p.settings_blocker = blocker(p.settings);
    }
    if (!game.facts.game || (game.facts.Manifest().saves.empty() && game.facts.game->manifest.saves.empty())) {
        p.saves_blocker = "unknown";
    } else {
        p.saves = FindSaves(game.facts);
        std::erase_if(p.saves, [&](const fs::path &s) { // some recomps name their settings file with the saves
            return std::any_of(p.settings.begin(), p.settings.end(), [&](const fs::path &f) { return system::SamePath(s, f); });
        });
        p.saves_blocker = blocker(p.saves);
    }
    return p;
}

UninstallPlan PlanUninstall(const UninstallPreview &preview, const UninstallChoices &choices, const std::vector<fs::path> &guarded) {
    UninstallPlan plan;
    if (!preview.blocker.empty()) return plan;
    plan.hide = preview.owner == LibraryEntry::Origin::RecompLauncher;
    if (choices.install && !preview.install.empty() && !PathGuarded(preview.install, guarded)) plan.install = preview.install;

    const bool remove_saves = choices.saves && preview.saves_blocker.empty();
    const bool remove_settings = choices.settings && preview.settings_blocker.empty();
    if (!remove_saves) plan.keep = preview.saves;
    if (!remove_settings) plan.keep.insert(plan.keep.end(), preview.settings.begin(), preview.settings.end());
    const auto take = [&](const std::vector<fs::path> &files) {
        for (const fs::path &f : files) {
            // the install takes what is in it, but for what is in a folder that is kept (settings among the saves)
            const bool goes = !plan.install.empty() && PathWithin(f, plan.install) &&
                              std::none_of(plan.keep.begin(), plan.keep.end(), [&](const fs::path &k) { return PathWithin(f, k); });
            if (!goes && !PathGuarded(f, guarded)) plan.remove.push_back(f);
        }
    };
    if (remove_saves) take(preview.saves);
    if (remove_settings) take(preview.settings);
    if (choices.copy && preview.copy_blocker.empty() && !preview.copy.empty() && !PathGuarded(preview.copy, guarded) &&
        !PathWithin(preview.install, preview.copy))
        plan.remove.push_back(preview.copy);
    return plan;
}

bool CarryOut(const UninstallPlan &plan, std::string *error) {
    system::TreeFailures failed;
    if (!plan.install.empty()) system::RemoveTree(plan.install, plan.keep, failed);
    for (const fs::path &p : plan.remove) {
        std::vector<fs::path> keep; // what is kept in it; a kept folder that holds it does not hold it back
        std::copy_if(plan.keep.begin(), plan.keep.end(), std::back_inserter(keep), [&](const fs::path &k) { return PathWithin(k, p) && !system::SamePath(k, p); });
        system::RemoveTree(p, keep, failed);
    }
    for (const auto &[path, ec] : failed) log::Warning("uninstall: {} not removed: {}", platform::ToUtf8(path), ec.message());
    if (!failed.empty() && error) *error = platform::ToUtf8(failed.front().first) + ": " + failed.front().second.message();
    return failed.empty();
}

} // namespace infinity::core::games
