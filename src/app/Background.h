#pragma once

#include <memory>
#include <string>

#include "core/i18n/TextCatalog.h"
#include "core/platform/AutoStart.h"
#include "core/settings/Settings.h"
#include "ui/host/SystemTray.h"
#include "ui/nav/Background.h"

namespace infinity::app {

// The player's choice for the window's close button, kept in settings ("on_close": "" the tray, "quit"), over the system's tray
// and its list of what starts with it. tray: null where there is to be none (Steam's Game Mode, a screenshot run).
class Background final : public ui::IBackground {
  public:
    Background(core::settings::ISettings &settings, std::unique_ptr<ui::ISystemTray> tray, core::platform::AutoStart autostart)
        : settings_(settings), tray_(std::move(tray)), autostart_(std::move(autostart)) {
        if (!tray_) return;
        autostart_.Follow();
        starts_ = autostart_.On();
    }

    bool HasTray() const override { return tray_ && tray_->Here(); }
    bool ClosesToTray() const override { return HasTray() && settings_.Get("on_close") != "quit"; }
    void CloseToTray(bool on) override { settings_.Set("on_close", on ? "" : "quit"); }
    bool CanStartWithSystem() const override { return tray_ != nullptr; }
    bool StartsWithSystem() const override { return starts_; }
    bool StartWithSystem(bool on) override {
        const bool done = autostart_.Set(on);
        starts_ = autostart_.On();
        return done;
    }

    ui::ISystemTray *Tray() const { return tray_.get(); }
    void Words(const core::i18n::ITextCatalog &text, const std::string &title) {
        if (tray_) tray_->Words(title, std::string(text.Get("tray.open")), std::string(text.Get("tray.quit")));
    }
    // Closed to the tray for the first time: said once where the launcher went.
    void Tell(const core::i18n::ITextCatalog &text) {
        if (!tray_ || settings_.Get("told_tray") == "1") return;
        if (tray_->Show({"tray", std::string(text.Get("tray.still.title")), std::string(text.Get("tray.still.body"))})) settings_.Set("told_tray", "1");
    }

  private:
    core::settings::ISettings &settings_;
    std::unique_ptr<ui::ISystemTray> tray_;
    core::platform::AutoStart autostart_;
    bool starts_ = false;
};

} // namespace infinity::app
