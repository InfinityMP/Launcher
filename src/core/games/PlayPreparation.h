#pragma once

#include <string>

#include "core/games/GameCommands.h"
#include "core/games/GameDescriptor.h"
#include "core/identity/AccountStore.h"

namespace infinity::core::games {

// What a game's online mod is pointed at for this start.
struct OnlineEndpoints {
    std::string server;   // the seat server's base URL; "" leaves the mod's own choice
    std::string identity; // the Identity Provider; "" leaves the mod's own
    std::string beholder; // the server directory; "" the mod's default (Infinity's)
    std::string player_identity; // the provider the launcher's player signs in at (whatever the server's is)
    int lobby_port = 0;          // where the server's games meet, on its own host, as its listing says; 0 not said, or a server neither Infinity's nor chosen
    bool listed = false;         // the directory has answered, and has that server
};

// Which server each game plays on, and the services the launcher uses (the player's choices, else Infinity's).
class IOnlineChoice {
  public:
    virtual ~IOnlineChoice() = default;
    virtual OnlineEndpoints For(const InfinityProfile &game) = 0;
};

// Runs right before a game starts (the game is not running, so its settings files can be written).
class IPlayPreparation {
  public:
    virtual ~IPlayPreparation() = default;
    virtual void BeforePlay(const InstallFacts &facts, const LaunchContext &context) = 0;
};

// The game's setting defaults (the redesigned interface) where the player has none; then, online, the mod's settings
// file pointed at the chosen server with the player's account there, so the game is online as the launcher's player
// with nothing to fill in. The account is the one kept in the shared store for the server's accounts (its provider's,
// else its own): an account of another origin never stays for a server to be shown. The mods keep it in this same file
// themselves; it is written whole (the name with its key) and never logged.
class ModSettingsPreparation final : public IPlayPreparation {
  public:
    ModSettingsPreparation(IOnlineChoice &choice, identity::IAccountStore &accounts) : choice_(choice), accounts_(accounts) {}
    void BeforePlay(const InstallFacts &facts, const LaunchContext &context) override;

  private:
    void PrepareMod(const InstallFacts &facts, const ModSpec::Online &online, const OnlineEndpoints &to);

    IOnlineChoice &choice_;
    identity::IAccountStore &accounts_;
};

} // namespace infinity::core::games
