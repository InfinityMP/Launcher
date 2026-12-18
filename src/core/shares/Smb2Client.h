#pragma once

#include <memory>
#include <mutex>

#include "core/shares/ShareClient.h"

namespace infinity::core::shares {

// The built-in userspace SMB2/3 client (libsmb2, github.com/sahlberg/libsmb2, LGPL-2.1, linked in): it needs nothing of
// the system (no mount, no root, no desktop daemon), so it reaches a share wherever the network does. It gives no
// folder on this machine: its shares are listed and their files copied here through IRemoteFiles.
class Smb2Client final : public IShareClient, public IRemoteFiles {
  public:
    Smb2Client();
    ~Smb2Client() override;

    std::string_view Name() const override { return "libsmb2"; }
    ShareOpened Open(const ShareAddress &a, const ShareLogin &login) override;
    ServerShares Shares(const ShareAddress &server, const ShareLogin &login) override;

    RemoteListing List(const ShareAddress &folder, const ShareLogin &login) override;
    int Kind(const ShareAddress &path, const ShareLogin &login) override;
    RemoteCopy Copy(const ShareAddress &from, const ShareLogin &login, const std::filesystem::path &to, const CopyProgress &progress) override;

    static constexpr int kConnectSeconds = 15; // a server that does not answer
    static constexpr int kCommandSeconds = 30; // a command it does not answer

  private:
    struct Session;
    // The share listed last stays connected (the explorer lists folder after folder of it).
    std::mutex mutex_;
    std::unique_ptr<Session> kept_;
};

} // namespace infinity::core::shares
