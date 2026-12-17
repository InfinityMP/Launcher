#include <doctest/doctest.h>

#include <map>
#include <string>

#include "app/HomeLayout.h"

using infinity::app::HomeLayout;
using infinity::core::system::SystemReport;

namespace {

class MemorySettings final : public infinity::core::settings::ISettings {
  public:
    std::string Get(std::string_view key) const override {
        const auto it = values.find(std::string(key));
        return it == values.end() ? "" : it->second;
    }
    void Set(std::string_view key, const std::string &value) override { values[std::string(key)] = value; }
    std::map<std::string, std::string> values;
};

} // namespace

TEST_CASE("home layout: desktop on a desktop, big screen on a handheld, until the player switches") {
    MemorySettings settings;
    const SystemReport pc;
    HomeLayout desk(settings, pc, false);
    CHECK(desk.Desktop());
    CHECK(desk.Switchable());
    desk.Switch();
    CHECK_FALSE(desk.Desktop());
    CHECK(settings.values["home_layout"] == "bigscreen");

    MemorySettings fresh;
    HomeLayout handheld(fresh, pc, true);
    CHECK_FALSE(handheld.Desktop());
    handheld.Switch();
    CHECK(handheld.Desktop());
}

TEST_CASE("home layout: a SteamOS handheld or gamescope is always big screen, with no switch") {
    MemorySettings settings;
    settings.values["home_layout"] = "desktop";
    SystemReport deck;
    deck.steam_deck = true;
    HomeLayout layout(settings, deck, false);
    CHECK_FALSE(layout.Desktop());
    CHECK_FALSE(layout.Switchable());
    layout.Switch();
    CHECK_FALSE(layout.Desktop());

    SystemReport gamescope;
    gamescope.gamescope = true;
    CHECK_FALSE(HomeLayout(settings, gamescope, false).Switchable());
}
