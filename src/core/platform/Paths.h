#pragma once

#include <filesystem>

namespace infinity::core::platform {

// The launcher's own data folder (settings, library, logs, caches):
//   Windows  %LOCALAPPDATA%\Infinity\Launcher
//   Linux    $XDG_DATA_HOME/infinity-launcher, else ~/.local/share/infinity-launcher
// Empty when the environment names no home at all.
std::filesystem::path LauncherDataDir();

// Reads an environment variable as a path; empty when unset or empty.
std::filesystem::path EnvPath(const char *name);

} // namespace infinity::core::platform
