#include "core/platform/ChildEnvironment.h"

#include <algorithm>
#include <array>
#include <string_view>

#if !defined(_WIN32)
#include <cstdlib>
#include <filesystem>
#include <unistd.h>

extern char **environ;
#endif

namespace infinity::core::platform {

namespace {

// The AppImage runtime's own variables, for the program inside it.
constexpr std::array<std::string_view, 4> kAppImageVariables = {"APPIMAGE", "APPDIR", "ARGV0", "OWD"};

// Lists of folders or files an AppRun may put its own in front of.
constexpr std::array<std::string_view, 16> kPathLists = {
    "LD_LIBRARY_PATH", "LD_PRELOAD",        "PATH",            "XDG_DATA_DIRS",          "XDG_CONFIG_DIRS",
    "PYTHONPATH",      "PERLLIB",           "PERL5LIB",        "QT_PLUGIN_PATH",         "QML2_IMPORT_PATH",
    "GTK_PATH",        "GIO_EXTRA_MODULES", "GST_PLUGIN_PATH", "GST_PLUGIN_SYSTEM_PATH", "GST_PLUGIN_SYSTEM_PATH_1_0",
    "GST_PLUGIN_PATH_1_0"};

std::string_view Trimmed(std::string_view path) {
    while (path.size() > 1 && path.back() == '/') path.remove_suffix(1);
    return path;
}

bool Under(std::string_view path, std::string_view folder) {
    folder = Trimmed(folder);
    if (folder.empty() || folder == "/") return false;
    path = Trimmed(path);
    return path.starts_with(folder) && (path.size() == folder.size() || path[folder.size()] == '/');
}

// A place inside the launcher's package: under APPDIR, or in an AppImage's mount.
bool InPackage(std::string_view path, const PackageFolders &own) {
    return Under(path, own.appdir) || path.find("/.mount_") != std::string_view::npos;
}

// Steam's runtime: ~/.steam/root/ubuntu12_32/steam-runtime/..., its pinned_libs_32/64.
bool SteamRuntime(std::string_view path) {
    return path.find("/steam-runtime") != std::string_view::npos || path.find("/ubuntu12_") != std::string_view::npos;
}

std::vector<std::string_view> Split(std::string_view value, std::string_view separators) {
    std::vector<std::string_view> out;
    size_t at = 0;
    while (at <= value.size()) {
        const size_t end = std::min(value.find_first_of(separators, at), value.size());
        out.push_back(value.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

bool Listed(std::string_view name) { return std::find(kPathLists.begin(), kPathLists.end(), name) != kPathLists.end(); }

std::string_view ValueOf(const std::vector<std::string> &env, std::string_view name, bool *found) {
    for (const std::string &e : env)
        if (e.size() > name.size() && e[name.size()] == '=' && std::string_view(e).starts_with(name)) {
            *found = true;
            return std::string_view(e).substr(name.size() + 1);
        }
    *found = false;
    return {};
}

} // namespace

std::vector<std::string> ChildEnvironment(const std::vector<std::string> &env, const PackageFolders &own, ChildKind kind) {
    const bool desktop = kind == ChildKind::Desktop;
    bool saved = false;
    const std::string_view system_libraries = ValueOf(env, "SYSTEM_LD_LIBRARY_PATH", &saved);

    std::vector<std::string> out;
    out.reserve(env.size());
    for (const std::string &entry : env) {
        const size_t eq = entry.find('=');
        if (eq == std::string::npos || eq == 0) {
            out.push_back(entry);
            continue;
        }
        const std::string_view name = std::string_view(entry).substr(0, eq);
        std::string_view value = std::string_view(entry).substr(eq + 1);
        if (std::find(kAppImageVariables.begin(), kAppImageVariables.end(), name) != kAppImageVariables.end()) continue;
        if (desktop && name == "LD_PRELOAD") continue;

        const bool libraries = name == "LD_LIBRARY_PATH";
        if (libraries && desktop && saved) value = system_libraries;
        if (!libraries && !Listed(name)) {
            // a single place of the package's (PYTHONHOME, GSETTINGS_SCHEMA_DIR...): it goes
            if (!value.empty() && value.front() == '/' && InPackage(value, own)) continue;
            out.push_back(entry);
            continue;
        }

        std::vector<std::string_view> kept;
        bool changed = libraries && desktop && saved, any = false;
        for (const std::string_view part : Split(value, name == "LD_PRELOAD" ? ": " : ":")) {
            bool drop = InPackage(part, own);
            if (libraries) {
                drop = drop || part.empty() || (desktop && SteamRuntime(part));
                for (const std::string &lib : own.libraries) drop = drop || (!lib.empty() && Trimmed(part) == Trimmed(lib));
            }
            changed = changed || drop;
            if (drop) continue;
            kept.push_back(part);
            any = any || !part.empty();
        }
        if (!changed) {
            out.push_back(entry);
            continue;
        }
        if (!any) continue; // nothing of the system's was in it
        std::string joined(name);
        joined += '=';
        for (size_t i = 0; i < kept.size(); ++i) {
            if (i) joined += ':';
            joined += kept[i];
        }
        out.push_back(std::move(joined));
    }
    return out;
}

#if !defined(_WIN32)

std::vector<std::string> CurrentEnvironment() {
    std::vector<std::string> out;
    for (char **e = environ; e && *e; ++e) out.emplace_back(*e);
    return out;
}

PackageFolders CurrentPackageFolders() {
    PackageFolders own;
    if (const char *appdir = std::getenv("APPDIR"); appdir && *appdir) own.appdir = appdir;
    char exe[4096] = {};
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n > 0) own.libraries.push_back((std::filesystem::path(std::string(exe, static_cast<size_t>(n))).parent_path() / "lib").string());
    return own;
}

#endif

} // namespace infinity::core::platform
