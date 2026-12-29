#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/online/PortalApi.h"
#include "core/settings/Settings.h"

namespace infinity::core::online {

// The lobbies that open, as the player is told of them. Three parts, none of which knows a window or a system's notifications:
// what the site answers (PortalApi::Alerts), what the player wants to hear and when (AlertSettings), and who asks it while the
// player can be told (LobbyAlerts). Whoever shows one is the launcher's (app/), a phone's app would be another.

// What the player wants, in settings: "alerts" ("off"), "alerts.quiet" ("22-8", hours of the day; "" never), "alerts.<game id>"
// ("off"). Everything is on until they say otherwise.
class AlertSettings {
  public:
    explicit AlertSettings(settings::ISettings &settings) : settings_(settings) {}
    bool On() const { return settings_.Get("alerts") != "off"; }
    void Turn(bool on) { settings_.Set("alerts", on ? "" : "off"); }
    bool Wants(const std::string &game_id) const { return On() && settings_.Get("alerts." + game_id) != "off"; }
    void Want(const std::string &game_id, bool on) { settings_.Set("alerts." + game_id, on ? "" : "off"); }
    // a friend's invitation ("alerts.friends": "off"), whatever of the lobbies
    bool OfFriends() const { return settings_.Get("alerts.friends") != "off"; }
    void TurnFriends(bool on) { settings_.Set("alerts.friends", on ? "" : "off"); }
    std::string Quiet() const { return settings_.Get("alerts.quiet"); }
    void KeepQuiet(const std::string &hours) { settings_.Set("alerts.quiet", hours); }

  private:
    settings::ISettings &settings_;
};

// An hour of the day (0 to 23) in "22-8": from the first on, until the second. "" or not such a text: never. Pure.
bool InQuietHours(std::string_view hours, int hour);
// It is one of the player's quiet hours, by this computer's clock.
bool QuietNow(const AlertSettings &settings);

// Asks for the alerts on a thread of its own, as often as the site says and only while the player can be told: until then it
// keeps its place, and what is still true when they are back is told then. A site without alerts is asked every half hour: it
// may have them before a launcher that sits in the tray for days starts again.
class LobbyAlerts {
  public:
    using Source = std::function<PortalResult<AlertList>(std::optional<int64_t> after)>; // blocking; on this thread
    // least: the shortest pause between two; the longer ones are counted in it.
    explicit LobbyAlerts(Source source, std::chrono::milliseconds least = std::chrono::seconds(15));
    ~LobbyAlerts();
    LobbyAlerts(const LobbyAlerts &) = delete;
    LobbyAlerts &operator=(const LobbyAlerts &) = delete;

    void CanTell(bool now);             // the player can be told of one now
    std::vector<LobbyAlert> Take();     // those that came since the last time
    std::vector<std::string> Follows(); // the games the player follows on the site, by their network id

  private:
    void Work();

    Source source_;
    std::chrono::milliseconds least_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::vector<LobbyAlert> come_;
    std::vector<std::string> follows_;
    bool can_tell_ = false, stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::online
