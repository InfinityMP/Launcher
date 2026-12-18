#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/shares/SecretStore.h"
#include "core/shares/ShareAddress.h"

namespace infinity::core::shares {

// The shares the player asked to remember: a line each in a file (smb://[domain;user@]server[:port]/share/folder,
// never a password), and their passwords in a secret store.
class ShareBook {
  public:
    ShareBook(std::filesystem::path file, ISecretStore &secrets) : file_(std::move(file)), secrets_(secrets) {}

    std::vector<ShareAddress> All();
    // The remembered entry for this share (its server and share), if any.
    std::optional<ShareAddress> Find(const ShareAddress &share);
    // Remembers it in place of what was kept for the same share, first in the list; its password to the secret store
    // (empty: the one kept for the same user stays).
    void Remember(const ShareAddress &a, const std::string &password);
    // Forgets it, its password too.
    void Forget(const ShareAddress &a);
    std::optional<std::string> Password(const ShareAddress &a);
    // The passwords outlive the launcher.
    bool PasswordsLast() const { return secrets_.Lasting(); }

    static constexpr size_t kMax = 24;

  private:
    static std::string SecretKey(const ShareAddress &a);
    std::vector<ShareAddress> Read();
    void Write(const std::vector<ShareAddress> &all);

    std::filesystem::path file_;
    ISecretStore &secrets_;
    std::mutex mutex_;
};

} // namespace infinity::core::shares
