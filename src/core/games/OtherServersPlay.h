#pragma once

// A game's start on a server that is not Infinity's, as its infinity.json describes it (OtherServers): what the game is told, and the
// sign-in and the ticket when the server needs them. Nothing here is about one game or one service.

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "core/games/InstallInspector.h"
#include "core/games/LaunchAdapter.h"
#include "core/games/TicketKeeper.h"
#include "core/games/WebAccount.h"
#include "core/system/Process.h"

namespace infinity::core::games {

class OtherServersPlay {
  public:
    explicit OtherServersPlay(std::shared_ptr<shares::ISecretStore> secrets, WebPost post = PostWeb) : secrets_(std::move(secrets)), post_(std::move(post)) {}
    // The launcher's own, its sessions kept in the system's protected store under data_dir.
    static std::unique_ptr<OtherServersPlay> Of(const std::filesystem::path &data_dir);

    // The player's account of that server, for that game's app alone, the same one each time; null: it has no sign-in of the launcher's.
    WebAccount *AccountOf(const InfinityProfile &game, const OtherServers::Server &server);

    struct Start {
        std::optional<OfflineStart> offline;             // the player is told: it goes to no server
        std::function<void(TicketKeeper::Running)> keep; // once the game runs: its ticket stays fresh ("": it has none)
    };
    // Blocking: spec made a start on that server.
    Start Prepare(system::ProcessSpec &spec, const InstallFacts &facts, const OtherServers::Server &server);

  private:
    std::shared_ptr<shares::ISecretStore> secrets_;
    WebPost post_;
    std::mutex mutex_;
    std::map<std::string, std::unique_ptr<WebAccount>> accounts_;
    TicketKeeper keeper_; // before accounts_ as they go: it asks them
};

} // namespace infinity::core::games
