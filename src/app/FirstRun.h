#pragma once

#include <string_view>

#include "core/settings/Settings.h"
#include "ui/nav/FirstRun.h"

namespace infinity::app {

// The welcome's mark, kept in settings ("welcomed": "1").
class FirstRun final : public ui::IFirstRun {
  public:
    explicit FirstRun(core::settings::ISettings &settings) : settings_(settings) {}

    bool Welcomed() const override { return settings_.Get(kKey) == "1"; }
    void MarkWelcomed() override {
        if (!Welcomed()) settings_.Set(kKey, "1");
    }

  private:
    static constexpr std::string_view kKey = "welcomed";
    core::settings::ISettings &settings_;
};

} // namespace infinity::app
