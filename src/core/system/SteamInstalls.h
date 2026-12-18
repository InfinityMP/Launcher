#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace infinity::core::system {

// Where Steam may be installed for this home folder (MKWMP's install-mkwmp.sh steam_roots): its own folder
// (~/.local/share/Steam), the links it keeps to it (~/.steam/steam, ~/.steam/root), Debian's package's
// (~/.steam/debian-installation), the Flatpak's (two layouts) and the snap's.
std::vector<std::filesystem::path> SteamRootCandidates(const std::filesystem::path &home);

// Those that are a Steam (steamapps/ or userdata/ in them), each once by its real path: ~/.steam/steam is a link to
// ~/.local/share/Steam, so the same install is found under several names.
std::vector<std::filesystem::path> ExistingSteamRoots(const std::vector<std::filesystem::path> &candidates);

// The "path" values of a libraryfolders.vdf (the key in any case, the \\ of a Windows path undone).
std::vector<std::string> ParseLibraryFolders(std::string_view vdf);

// A Steam's libraries: itself, then those its steamapps/libraryfolders.vdf lists (another drive, the SD card under
// /run/media), each once by its real path, only those there now (a card taken out is not).
std::vector<std::filesystem::path> SteamLibraries(const std::filesystem::path &root);

} // namespace infinity::core::system
