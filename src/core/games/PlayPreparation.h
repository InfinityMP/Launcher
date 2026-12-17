#pragma once

#include <string>

#include "core/games/GameCommands.h"
#include "core/games/GameDescriptor.h"

namespace infinity::core::games {

// What a game's online mod is pointed at for this start.
struct OnlineEndpoints {
    std::string server;   // the seat server's base URL; "" leaves the mod's own choice
    std::string identity; // the Identity Provider; "" leaves the mod's own
    std::string beholder; // the server directory; "" the mod's default (Infinity's)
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
// file pointed at the chosen server and the launcher's account (the shared store, never a secret written here), so
// picking Online in the game takes a seat as the launcher's player at once.
class ModSettingsPreparation final : public IPlayPreparation {
  public:
    explicit ModSettingsPreparation(IOnlineChoice &choice) : choice_(choice) {}
    void BeforePlay(const InstallFacts &facts, const LaunchContext &context) override;

  private:
    IOnlineChoice &choice_;
};

} // namespace infinity::core::games
