#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/shares/ShareAddress.h"

namespace infinity::core::shares {

// Why a share could not be reached.
enum class ShareError : uint8_t {
    None,
    NeedsLogin,  // a guest is not let in
    WrongLogin,  // that user name and password were refused
    NoShare,     // the server has no such share (or no such folder in it)
    Unreachable, // the server does not answer (its name unknown, nothing there)
    TimedOut,    // it answered too late
    Unavailable, // this way of opening shares is not on this system
    Failed,      // anything else (detail says what)
};

// A share opened: its folder on this machine, or (remote) a share only the launcher's own client reads, whose path is
// its smb:// address.
struct ShareOpened {
    ShareError error = ShareError::Failed;
    std::string folder;
    bool remote = false;
    std::string detail;
};

struct ServerShares {
    ShareError error = ShareError::Unavailable;
    std::vector<std::string> names;
    std::string detail;
};

// One way of opening a share (the system's network connections, a mount, a FUSE daemon, a userspace client).
class IShareClient {
  public:
    virtual ~IShareClient() = default;
    virtual std::string_view Name() const = 0;
    // Opens a.Root() and gives a's folder in it. Takes long when the server is gone: never on the window's thread.
    virtual ShareOpened Open(const ShareAddress &a, const ShareLogin &login) = 0;
    // A server's shares (disk shares a person opens: no IPC$, no hidden "name$").
    virtual ServerShares Shares(const ShareAddress & /*server*/, const ShareLogin & /*login*/) { return {}; }
};

struct RemoteEntry {
    std::string name;
    bool folder = false;
    long long size = -1, mtime = 0; // mtime: seconds since 1970 UTC
};

struct RemoteListing {
    ShareError error = ShareError::Failed;
    std::vector<RemoteEntry> entries;
    std::string detail;
};

// Bytes copied of the whole; false stops the copy.
using CopyProgress = std::function<bool(uint64_t done, uint64_t total)>;

struct RemoteCopy {
    ShareError error = ShareError::Failed;
    bool cancelled = false;
    std::string detail;
};

// A share read without a folder on this machine (the userspace client): its folders listed and its files copied here.
class IRemoteFiles {
  public:
    virtual ~IRemoteFiles() = default;
    virtual RemoteListing List(const ShareAddress &folder, const ShareLogin &login) = 0;
    // -1 not there, 0 a file, 1 a folder
    virtual int Kind(const ShareAddress &path, const ShareLogin &login) = 0;
    // A file, or a folder with all under it, to `to` (which it becomes). Streamed: progress after each piece.
    virtual RemoteCopy Copy(const ShareAddress &from, const ShareLogin &login, const std::filesystem::path &to, const CopyProgress &progress) = 0;
};

// ---- which ways there are, in which order
enum class ClientKind : uint8_t { Windows, Mounted, KioFuse, Gvfs, Userspace };

// What this system has: Windows' own network connections; on Linux, KDE's kio-fuse (D-Bus activatable), GVfs's smb
// backend, the built-in userspace client.
struct ShareSystem {
    bool windows = false, kio_fuse = false, gvfs_smb = false, userspace = false;
};

// The ways to try, first to last: Windows alone; elsewhere a share already mounted (cifs, GVfs, kio-fuse), then
// kio-fuse and GVfs (a real folder: a game copy can be read in place), then the userspace client (no folder: copied).
std::vector<ClientKind> ClientOrder(const ShareSystem &s);
// After this answer no other way is tried (opened, or the server does not answer at all).
bool StopsChain(ShareError e);
// The answer that says more of two failures (a refused login says more than "failed").
ShareError MoreTelling(ShareError a, ShareError b);

// The ways in order behind one client: the first that opens the share answers; else the most telling failure.
class ShareChain final : public IShareClient {
  public:
    explicit ShareChain(std::vector<std::unique_ptr<IShareClient>> clients) : clients_(std::move(clients)) {}
    std::string_view Name() const override { return "chain"; }
    ShareOpened Open(const ShareAddress &a, const ShareLogin &login) override;
    ServerShares Shares(const ShareAddress &server, const ShareLogin &login) override;
    bool Empty() const { return clients_.empty(); }

  private:
    std::vector<std::unique_ptr<IShareClient>> clients_;
};

// This system's chain, from what it has; *remote: the userspace client's files (null when it is not built in).
std::unique_ptr<ShareChain> MakeSystemShares(IRemoteFiles **remote);

// The shares this system has open now, each with its folder: Windows' connections without a drive letter (a mapped
// drive is a drive among the others); on Linux cifs / smb3 mounts and GVfs's.
std::vector<std::pair<ShareAddress, std::string>> OpenSystemShares();

} // namespace infinity::core::shares
