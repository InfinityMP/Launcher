#pragma once

#include <map>
#include <string>

#include "core/settings/Settings.h"

namespace infinity::core::online {

// Whether the player's Discord shows what they play, in settings: "discord" ("off"). On until they say otherwise. One choice
// for every game: the Infinity SDK in each of them talks to Discord, and reads INFINITY_DISCORD once, when the game starts.
class DiscordStatus {
  public:
    explicit DiscordStatus(settings::ISettings &settings) : settings_(settings) {}
    bool On() const { return settings_.Get("discord") != "off"; }
    void Turn(bool on) { settings_.Set("discord", on ? "" : "off"); }
    // What a game is told of it, as its environment: always, so that one the launcher itself was started with does not count.
    std::map<std::string, std::string> Environment() const { return {{"INFINITY_DISCORD", On() ? "1" : "0"}}; }

  private:
    settings::ISettings &settings_;
};

} // namespace infinity::core::online
