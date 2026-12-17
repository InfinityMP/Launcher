#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace infinity::core::platform {

// The launcher's own data folder (settings, library, logs, caches):
//   Windows  %LOCALAPPDATA%\Infinity\Launcher
//   Linux    $XDG_DATA_HOME/infinity-launcher, else ~/.local/share/infinity-launcher
// Empty when the environment names no home at all.
std::filesystem::path LauncherDataDir();

// Reads an environment variable as a path; empty when unset or empty.
std::filesystem::path EnvPath(const char *name);

// A path as UTF-8 text (logs, messages, the C libraries), and back.
std::string ToUtf8(const std::filesystem::path &path);
std::filesystem::path FromUtf8(std::string_view text);

} // namespace infinity::core::platform
