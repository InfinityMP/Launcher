#pragma once

#include <functional>

#include "core/settings/Settings.h"
#include "ui/nav/InterfaceSize.h"

namespace infinity::app {

// Automatic: a handheld's size (100) on a handheld (Steam Deck, gamescope, a screen of 1280 x 800 or less), else a
// desktop's (80), where the handheld's would be absurdly large. INFINITY_UI_SCALE, when set, wins (screenshots).
int AutomaticPercent(bool handheld);

// A Steam Deck or another handheld: Steam's Gaming Mode, SteamOS's flag, or a screen no larger than the Deck's (the
// window must be open: it reads the screen).
bool Handheld();

// The launcher's size: the player's choice kept in settings ("ui_scale", a percent), else automatic.
class InterfaceSize final : public ui::IInterfaceSize {
  public:
    explicit InterfaceSize(core::settings::ISettings &settings);

    // The factor the window's stage is drawn at (kit Metrics::ui_scale).
    float Scale() const;
    // Called after the size changed.
    std::function<void()> on_change;

    std::vector<int> Options() const override { return {70, 80, 90, 100, 110, 125}; }
    int Chosen() const override { return chosen_; }
    int Automatic() const override { return automatic_; }
    void Choose(int percent) override;

  private:
    core::settings::ISettings &settings_;
    int chosen_ = 0, automatic_ = 100, forced_ = 0;
};

} // namespace infinity::app
