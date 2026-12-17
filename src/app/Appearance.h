#pragma once

#include <functional>

#include "core/settings/Settings.h"
#include "ui/nav/Appearance.h"

namespace infinity::app {

// Light or dark: the player's choice kept in settings ("appearance": system, dark, light), else the system's (and
// dark where the system says nothing). INFINITY_THEME (dark, light), when set, wins (screenshots).
class Appearance final : public ui::IAppearance {
  public:
    explicit Appearance(core::settings::ISettings &settings);

    // Dark or light, now.
    bool Dark() const;
    // The system's theme changed: true when the launcher's did with it.
    bool SystemChanged();
    // Called after the choice changed.
    std::function<void()> on_change;

    Mode Chosen() const override { return chosen_; }
    Mode SystemMode() const override;
    void Choose(Mode mode) override;

  private:
    core::settings::ISettings &settings_;
    Mode chosen_ = Mode::System, forced_ = Mode::System;
    bool dark_ = true;
};

} // namespace infinity::app
