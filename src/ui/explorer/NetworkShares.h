#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/shares/SecretStore.h"
#include "core/shares/ShareAddress.h"
#include "core/shares/ShareBook.h"
#include "core/shares/ShareClient.h"
#include "ui/explorer/Explorer.h"

namespace infinity::ui {

// The explorer's network shares (SMB): the ones open now, the ones the player asked to remember (their address and
// user in a file, their password in the secret store), a server's shares, and connecting to one through the system's
// chain of ways (core/shares). A share opened by the userspace client has no folder here: its path is its smb://
// address (unescaped), listed and copied through IRemoteFiles.
class NetworkShares {
  public:
    // The system's: its chain, its secret store (passwords under secrets_dir).
    NetworkShares(std::filesystem::path remembered, const std::filesystem::path &secrets_dir);
    // Given parts (tests).
    NetworkShares(std::filesystem::path remembered, std::unique_ptr<core::shares::ISecretStore> secrets, std::unique_ptr<core::shares::IShareClient> client,
                  core::shares::IRemoteFiles *remote);

    // The shares as places: open now, then remembered ones not open (their address as the path).
    std::vector<FsPlace> Places();
    // A server's shares when path is a server alone ("\\nas", "smb://nas"); nothing for any other path.
    std::optional<FsListing> ListServer(const std::string &path);
    // Connects with the form's fields; remembers the share (or forgets it) as the form says.
    ShareResult Open(const core::shares::ShareForm &form);
    // Connects to an address with what is known of it: the remembered login, this session's, else as a guest.
    ShareResult OpenKnown(const std::string &address);
    // The form for an address: what is remembered of its share (never the password), else what the address says.
    std::optional<core::shares::ShareForm> FormFor(const std::string &address);
    bool Remembered(const std::string &address);
    bool PasswordKept(const std::string &address);
    void Forget(const std::string &address);
    bool PasswordsLast() const { return secrets_->Lasting(); }

    // ---- the userspace client's shares (smb:// paths)
    bool IsRemote(const std::string &path);
    std::optional<FsListing> ListRemote(const std::string &path);
    int KindRemote(const std::string &path);
    // Copies a remote file or folder to `to`.
    core::shares::RemoteCopy CopyRemote(const std::string &path, const std::filesystem::path &to, const core::shares::CopyProgress &progress);

  private:
    struct Session {
        core::shares::ShareAddress share; // the root
        core::shares::ShareLogin login;
        std::string root; // its folder here, or its smb:// address (remote)
        bool remote = false;
    };

    ShareResult Connect(const core::shares::ShareAddress &a, const core::shares::ShareLogin &login);
    std::optional<core::shares::ShareLogin> KnownLogin(const core::shares::ShareAddress &a);
    std::optional<Session> SessionOf(const core::shares::ShareAddress &a);
    // An smb:// path of a remote share, read as it is (not unescaped): its share and folder.
    std::optional<core::shares::ShareAddress> RemoteAddress(const std::string &path);

    std::unique_ptr<core::shares::ISecretStore> secrets_;
    core::shares::ShareBook book_;
    std::unique_ptr<core::shares::IShareClient> client_;
    core::shares::IRemoteFiles *remote_ = nullptr;

    std::mutex mutex_; // Open runs off the window's thread
    std::vector<Session> sessions_;
    std::vector<std::pair<std::string, core::shares::ShareLogin>> server_logins_; // a server's key -> the login that listed it
    struct Listed {
        std::string key;
        std::vector<std::string> names;
        std::chrono::steady_clock::time_point when;
    } listed_; // the shares a connection to a server just listed, shown without asking again
};

} // namespace infinity::ui
