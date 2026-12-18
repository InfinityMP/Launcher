#include "core/games/Uninstall.h"

#include <algorithm>
#include <cwctype>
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

// A path's parts, without the empty one a trailing separator leaves; letter case folded on Windows.
std::vector<fs::path::string_type> Parts(const fs::path &p) {
    std::vector<fs::path::string_type> parts;
    for (const fs::path &part : Normal(p)) {
        fs::path::string_type s = part.native();
        if (s.empty()) continue;
#if defined(_WIN32)
        for (auto &c : s) c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
#endif
        parts.push_back(std::move(s));
    }
    return parts;
}

bool IsUnc(const fs::path &p) {
    const std::string s = platform::ToUtf8(p);
    return s.size() > 2 && (s[0] == '\\' || s[0] == '/') && (s[1] == '\\' || s[1] == '/');
}

// * any run of characters, ? one (ASCII letter case aside on Windows).
bool Matches(std::string_view name, std::string_view pattern) {
    auto same = [](char a, char b) {
#if defined(_WIN32)
        auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        return lower(a) == lower(b);
#else
        return a == b;
#endif
    };
    size_t n = 0, p = 0, star = std::string_view::npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || same(pattern[p], name[n]))) ++n, ++p;
        else if (p < pattern.size() && pattern[p] == '*') star = p++, mark = n;
        else if (star != std::string_view::npos) p = star + 1, n = ++mark;
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

bool Wild(const std::string &s) { return s.find_first_of("*?") != std::string::npos; }

// The paths a pattern names that are there: each name with * or ? matched against its folder's.
std::vector<fs::path> Glob(const fs::path &pattern) {
    std::error_code ec;
    if (!Wild(platform::ToUtf8(pattern))) {
        if (fs::exists(pattern, ec)) return {pattern};
        return {};
    }
    std::vector<fs::path> at = {pattern.root_path()};
    for (const fs::path &part : pattern.relative_path()) {
        const std::string name = platform::ToUtf8(part);
        if (name.empty()) continue;
        std::vector<fs::path> next;
        for (const fs::path &dir : at) {
            if (!Wild(name)) {
                if (fs::exists(dir / part, ec)) next.push_back(dir / part);
                continue;
            }
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
                if (Matches(platform::ToUtf8(it->path().filename()), name)) next.push_back(it->path());
        }
        at = std::move(next);
    }
    std::sort(at.begin(), at.end());
    return at;
}

// Removes path and everything in it; a file kept read-only is made writable first.
void RemoveAll(const fs::path &path, std::error_code &ec) {
    ec.clear();
    fs::remove_all(path, ec);
    if (!ec) return;
    std::error_code walk;
    fs::permissions(path, fs::perms::owner_write, fs::perm_options::add, walk);
    for (fs::recursive_directory_iterator it(path, walk), end; !walk && it != end; it.increment(walk))
        fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add | fs::perm_options::nofollow, walk);
    ec.clear();
    fs::remove_all(path, ec);
}

// Removes path but what keep names in it (and the folders on the way to those).
void RemoveExcept(const fs::path &path, const std::vector<fs::path> &keep, std::vector<std::pair<fs::path, std::error_code>> &failed) {
    std::error_code ec;
    if (!fs::exists(fs::symlink_status(path, ec))) return;
    bool holds = false;
    for (const fs::path &k : keep) {
        if (PathWithin(path, k)) return; // kept whole
        holds = holds || PathWithin(k, path);
    }
    if (!holds || fs::is_symlink(fs::symlink_status(path, ec))) {
        RemoveAll(path, ec);
        if (ec) failed.emplace_back(path, ec);
        return;
    }
    std::vector<fs::path> children;
    for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) children.push_back(it->path());
    if (ec) failed.emplace_back(path, ec);
    for (const fs::path &child : children) RemoveExcept(child, keep, failed);
}

} // namespace

bool PathWithin(const fs::path &path, const fs::path &folder) {
    if (path.empty() || folder.empty()) return false;
    const auto p = Parts(path), f = Parts(folder);
    return f.size() <= p.size() && std::equal(f.begin(), f.end(), p.begin());
}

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

std::vector<fs::path> FindSaves(const InstallFacts &facts) {
    std::vector<fs::path> out;
    if (!facts.game) return out;
    const Placeholders places = facts.Places();
    for (const std::string &text : facts.Manifest().saves) {
        // a place it names that this computer has no value for ({appdata} unset) names nothing
        if (text.starts_with('{')) {
            const std::string head = text.substr(0, text.find('}') + 1);
            const std::string value = places.Expand(head);
            if (value.empty() || value == head) continue;
        }
        const fs::path pattern = places.Path(text);
        if (platform::ToUtf8(pattern).find('{') != std::string::npos) continue;
        for (const fs::path &p : Glob(pattern))
            if (std::none_of(out.begin(), out.end(), [&](const fs::path &o) { return PathWithin(p, o) && PathWithin(o, p); })) out.push_back(p);
    }
    return out;
}

UninstallPreview PreviewUninstall(const LibraryGame &game, bool recomplauncher, const std::vector<fs::path> &guarded) {
    UninstallPreview p;
    p.install = Normal(game.entry.install);
    p.recomplauncher = recomplauncher;
    std::error_code ec;

    if (game.entry.copy.empty()) {
        p.copy_blocker = "unknown";
    } else {
        p.copy = Normal(game.entry.copy);
        p.copy_on_network = PathOnNetwork(p.copy);
        // a share is not asked whether it is there (an absent computer takes long to answer): the removal will say
        if (!p.copy_on_network && !fs::exists(p.copy, ec)) p.copy_blocker = "missing";
        else if (PathGuarded(p.copy, guarded) || PathWithin(p.install, p.copy)) p.copy_blocker = "unsafe";
    }

    if (!game.facts.game || game.facts.Manifest().saves.empty()) {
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
    plan.hide = preview.recomplauncher;
    const bool take_install = !preview.recomplauncher || choices.recomplauncher_install;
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
    std::vector<std::pair<fs::path, std::error_code>> failed;
    if (!plan.install.empty()) RemoveExcept(plan.install, plan.keep, failed);
    for (const fs::path &p : plan.remove) {
        std::error_code ec;
        if (!fs::exists(fs::symlink_status(p, ec))) continue;
        RemoveAll(p, ec);
        if (ec) failed.emplace_back(p, ec);
    }
    for (const auto &[path, ec] : failed) log::Warning("uninstall: {} not removed: {}", platform::ToUtf8(path), ec.message());
    if (!failed.empty() && error) *error = platform::ToUtf8(failed.front().first) + ": " + failed.front().second.message();
    return failed.empty();
}

} // namespace infinity::core::games
