#include "core/platform/Paths.h"

#include "core/platform/Candidate.h"

#include <algorithm>
#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#include <string>
#include <windows.h>
#endif

namespace infinity::core::platform {

std::filesystem::path EnvPath(const char *name) {
#ifdef _WIN32
    // The wide variant: a user name outside the ANSI code page must survive.
    std::wstring wide(name, name + std::char_traits<char>::length(name));
    const wchar_t *value = _wgetenv(wide.c_str());
#else
    const char *value = std::getenv(name);
#endif
    if (!value || !*value) return {};
    return std::filesystem::path(value);
}

namespace {
std::filesystem::path &UsedDataDir() {
    static std::filesystem::path used;
    return used;
}
} // namespace

void UseLauncherDataDir(const std::filesystem::path &folder) { UsedDataDir() = folder; }

std::filesystem::path LauncherDataDir() { return UsedDataDir().empty() ? UserLauncherDataDir() : UsedDataDir(); }

std::filesystem::path ProgramFile() {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (n == 0 || n >= path.size()) return {};
    path.resize(n);
    return std::filesystem::path(path);
#else
    if (const auto appimage = EnvPath("APPIMAGE"); !appimage.empty()) return appimage;
    std::error_code ec;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::filesystem::path() : self;
#endif
}

std::filesystem::path UserLauncherDataDir() {
#ifdef _WIN32
    const auto base = EnvPath("LOCALAPPDATA");
    return base.empty() ? base : base / "Infinity" / (Candidate() ? "Launcher Preview" : "Launcher");
#else
    const char *own = Candidate() ? "infinity-launcher-preview" : "infinity-launcher";
    if (const auto xdg = EnvPath("XDG_DATA_HOME"); !xdg.empty()) return xdg / own;
    const auto home = EnvPath("HOME");
    return home.empty() ? home : home / ".local" / "share" / own;
#endif
}

} // namespace infinity::core::platform

namespace infinity::core::platform {

std::string ToUtf8(const std::filesystem::path &path) {
    const std::u8string s = path.u8string();
    return std::string(s.begin(), s.end());
}

std::string AccountsDir() {
    if (const auto forced = EnvPath("INFINITY_ACCOUNTS_DIR"); !forced.empty()) return ToUtf8(forced);
    const auto data = Candidate() ? LauncherDataDir() : std::filesystem::path();
    return data.empty() ? "" : ToUtf8(data / "accounts");
}

std::filesystem::path FromUtf8(std::string_view text) { return std::filesystem::path(std::u8string(text.begin(), text.end())); }

std::filesystem::path FindOnPath(std::string_view name) {
    const std::string dirs = ToUtf8(EnvPath("PATH"));
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::error_code ec;
    for (size_t at = 0; at <= dirs.size();) {
        const size_t end = std::min(dirs.find(sep, at), dirs.size());
        if (end > at) {
            const std::filesystem::path candidate = FromUtf8(std::string_view(dirs).substr(at, end - at)) / FromUtf8(name);
            if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
        }
        at = end + 1;
    }
    return {};
}

bool MakeExecutable(const std::filesystem::path &program) {
#ifdef _WIN32
    (void)program;
    return true;
#else
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::perms now = fs::status(program, ec).permissions();
    if (ec) return false;
    if ((now & fs::perms::owner_exec) != fs::perms::none) return true;
    // as chmod +x would: whoever may read it may run it
    fs::perms add = fs::perms::owner_exec;
    if ((now & fs::perms::group_read) != fs::perms::none) add |= fs::perms::group_exec;
    if ((now & fs::perms::others_read) != fs::perms::none) add |= fs::perms::others_exec;
    fs::permissions(program, add, fs::perm_options::add, ec);
    return !ec;
#endif
}

} // namespace infinity::core::platform
