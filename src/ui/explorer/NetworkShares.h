#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "ui/explorer/Explorer.h"

namespace infinity::ui {

// A network share's address, as the player may type it: "\\nas\games\mkw", "//nas/games", "smb://nas/games/mkw",
// "\\nas" (a server alone: its shares).
struct ShareAddress {
    std::string server, share, rest; // rest: the folders under the share, '/' between them

    // smb://server/share/rest (as Linux names it); \\server\share\rest (as Windows does)
    std::string Url() const;
    std::string Unc() const;
};
std::optional<ShareAddress> ParseShareAddress(const std::string &text);

// The machine's network shares (SMB): the ones connected or mounted now, the ones the player opened before (kept by
// address in a file, never a password), a server's shares, and connecting to one. Windows: its own network
// connections (WNet, NetShareEnum), the share's UNC path then listed as any folder. Linux: mounts, GVfs's included
// (/run/user/<uid>/gvfs), and gio mount (the desktop's own way) to open one; the share is then a folder.
class NetworkShares {
  public:
    explicit NetworkShares(std::filesystem::path remembered);

    // The shares as places: connected or mounted, then remembered ones not open now (their address as the path).
    std::vector<FsPlace> Places();
    // A server's shares when path is a server alone ("\\nas", "smb://nas"); nothing for any other path.
    std::optional<FsListing> ListServer(const std::string &path);
    // Connects (user empty: as the player is, or as a guest) and remembers the share.
    ShareResult Open(const std::string &address, const std::string &user, const std::string &password);

  private:
    void Remember(const ShareAddress &a);
    std::vector<std::string> Remembered();

    std::filesystem::path file_;
    std::mutex mutex_; // Open runs off the window's thread
};

} // namespace infinity::ui
