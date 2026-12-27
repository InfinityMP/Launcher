#pragma once

#include <string>
#include <vector>

#include "core/games/PlayPreparation.h"
#include "core/online/Endpoints.h"
#include "core/online/ServerDirectory.h"
#include "core/settings/Settings.h"

namespace infinity::core::online {

// The server the player picked for each game ("" automatic: Infinity's official one, else the first listed).
class IServerChoice {
  public:
    virtual ~IServerChoice() = default;
    virtual std::string Chosen(const std::string &game_id) const = 0;
    virtual void Choose(const std::string &game_id, const std::string &address) = 0;
    // The server a game was last pointed at, as its listing said: what holds while the directory has not answered.
    struct Known {
        std::string address, identity; // identity "": the server's own accounts
        int lobby_port = 0;            // ServerListing's
        bool official = false;         // Infinity's own then
        bool operator==(const Known &) const = default;
    };
    virtual Known LastKnown(const std::string &game_id) const = 0; // address "": none yet
    virtual void Remember(const std::string &game_id, const Known &server) = 0;
};

// Kept in settings as "server.<game id>", the last one known as "server_last.<game id>" ("<address> <identity>") and
// "server_lobby.<game id>" ("<lobby port> <address>", on its own so that an older launcher reads the first as it always did);
// "server_official.<game id>" is its address when it was Infinity's.
class SettingsServerChoice final : public IServerChoice {
  public:
    explicit SettingsServerChoice(settings::ISettings &settings) : settings_(settings) {}
    std::string Chosen(const std::string &game_id) const override { return settings_.Get("server." + game_id); }
    void Choose(const std::string &game_id, const std::string &address) override { settings_.Set("server." + game_id, address); }
    Known LastKnown(const std::string &game_id) const override;
    void Remember(const std::string &game_id, const Known &server) override;

  private:
    settings::ISettings &settings_;
};

// The automatic pick among a game's listings: the first official one, else the first; nothing when none is listed.
const ServerListing *AutomaticServer(const std::vector<ServerListing> &servers);

// What a game's mod is pointed at: the server picked (or the automatic one), the Identity Provider that server's
// accounts come from (as its listing says), and the Beholder when it is not Infinity's.
class PlayerOnlineChoice final : public games::IOnlineChoice {
  public:
    PlayerOnlineChoice(IServerChoice &choice, IServerDirectory &directory, const IEndpoints &endpoints)
        : choice_(choice), directory_(directory), endpoints_(endpoints) {}
    games::OnlineEndpoints For(const games::InfinityProfile &game) override;

  private:
    IServerChoice &choice_;
    IServerDirectory &directory_;
    const IEndpoints &endpoints_;
};

} // namespace infinity::core::online