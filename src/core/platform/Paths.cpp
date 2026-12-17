#include "core/platform/Paths.h"

#include <cstdlib>

#ifdef _WIN32
#include <string>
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

std::filesystem::path LauncherDataDir() {
#ifdef _WIN32
    const auto base = EnvPath("LOCALAPPDATA");
    return base.empty() ? base : base / "Infinity" / "Launcher";
#else
    if (const auto xdg = EnvPath("XDG_DATA_HOME"); !xdg.empty()) return xdg / "infinity-launcher";
    const auto home = EnvPath("HOME");
    return home.empty() ? home : home / ".local" / "share" / "infinity-launcher";
#endif
}

} // namespace infinity::core::platform

namespace infinity::core::platform {

std::string ToUtf8(const std::filesystem::path &path) {
    const std::u8string s = path.u8string();
    return std::string(s.begin(), s.end());
}

std::filesystem::path FromUtf8(std::string_view text) { return std::filesystem::path(std::u8string(text.begin(), text.end())); }

} // namespace infinity::core::platform
