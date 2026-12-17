#pragma once

#include "core/settings/Settings.h"
#include "core/system/Runner.h"
#include "ui/nav/HomeLayout.h"

namespace infinity::app {

// Home's layout by the device: always big screen on a SteamOS handheld (or in gamescope), big screen by default on
// another handheld, desktop by default on a desktop or a notebook; the player's switch kept in settings ("home_layout":
// "desktop" or "bigscreen"). INFINITY_HOME_LAYOUT, when set, wins without being kept (screenshots).
class HomeLayout final : public ui::IHomeLayout {
  public:
    // handheld: the screen says so (see InterfaceSize's Handheld)
    HomeLayout(core::settings::ISettings &settings, const core::system::SystemReport &system, bool handheld);

    bool Desktop() const override;
    bool Switchable() const override { return !locked_; }
    void Switch() override;

  private:
    core::settings::ISettings &settings_;
    bool locked_ = false, handheld_ = false;
    int forced_ = -1; // -1 none, 0 big screen, 1 desktop
};

} // namespace infinity::app
