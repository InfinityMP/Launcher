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
    // opened before (their addresses).
    MachineFiles(std::vector<std::string> steam_roots, std::filesystem::path shares_file)
        : steam_roots_(std::move(steam_roots)), shares_(std::move(shares_file)) {}

    std::vector<FsPlace> Places() override;
    FsListing List(const std::string &folder) override;
    int Kind(const std::string &path) override;
    bool CanOpenExternally() override;
    void OpenExternally(const std::string &folder) override;
    bool Networked() override { return true; }
    ShareResult OpenShare(const std::string &address, const std::string &user, const std::string &password) override;

  private:
    std::vector<std::string> steam_roots_;
    NetworkShares shares_;
};

// The explorer's words from the launcher's catalog.
ExplorerText MakeExplorerText(const core::i18n::ITextCatalog &text);

} // namespace infinity::ui
