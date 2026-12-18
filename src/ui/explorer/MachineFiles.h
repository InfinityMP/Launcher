#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/i18n/TextCatalog.h"
#include "ui/explorer/Explorer.h"
#include "ui/explorer/NetworkShares.h"

namespace infinity::ui {

// The explorer's machine side: this computer's places (the player's folders, Steam's libraries, the drives and
// mounts with their free space) and listings, through std::filesystem and SDL's user folders.
class MachineFiles final : public FileSource {
  public:
    // steam_roots: where Steam is installed (the system scan's), for its libraries; shares_file: the network shares
    // remembered (their addresses and users); secrets_dir: their passwords, where the system's store keeps them;
    // copies_dir: what is picked in a share only the launcher reads, copied here (emptied when the launcher starts).
    MachineFiles(std::vector<std::string> steam_roots, std::filesystem::path shares_file, const std::filesystem::path &secrets_dir,
                 std::filesystem::path copies_dir)
        : steam_roots_(std::move(steam_roots)), shares_(std::move(shares_file), secrets_dir), copies_(std::move(copies_dir)) {}

    std::vector<FsPlace> Places() override;
    FsListing List(const std::string &folder) override;
    int Kind(const std::string &path) override;
    bool CanOpenExternally() override;
    void OpenExternally(const std::string &folder) override;
    bool Networked() override { return true; }
    ShareResult OpenShare(const core::shares::ShareForm &form) override { return shares_.Open(form); }
    ShareResult OpenKnownShare(const std::string &address) override { return shares_.OpenKnown(address); }
    std::optional<core::shares::ShareForm> ShareFormFor(const std::string &address) override { return shares_.FormFor(address); }
    bool ShareRemembered(const std::string &address) override { return shares_.Remembered(address); }
    bool SharePasswordKept(const std::string &address) override { return shares_.PasswordKept(address); }
    void ForgetShare(const std::string &address) override { shares_.Forget(address); }
    bool SharePasswordsLast() override { return shares_.PasswordsLast(); }
    bool SharePortSettable() override;
    bool IsRemote(const std::string &path) override { return shares_.IsRemote(path); }
    CopyResult CopyHere(const std::string &path, const std::function<bool(uint64_t, uint64_t)> &progress) override;

  private:
    std::vector<std::string> steam_roots_;
    NetworkShares shares_;
    std::filesystem::path copies_;
};

// The explorer's words from the launcher's catalog.
ExplorerText MakeExplorerText(const core::i18n::ITextCatalog &text);

} // namespace infinity::ui
