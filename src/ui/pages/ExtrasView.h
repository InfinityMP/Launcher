#pragma once

#include <cstdint>
#include <string>

#include "core/games/AppExtras.h"
#include "core/games/AppFiles.h"
#include "core/games/InstallInspector.h"
#include "core/i18n/TextCatalog.h"
#include "ui/nav/Navigator.h"

namespace kit {
class Ui;
}

namespace infinity::ui {

// "Cross-play with Nintendo Switch, PlayStation 5"; "" for an app on no console (or null).
std::string CrossPlayTip(const core::i18n::ITextCatalog &text, const core::games::AppExtras *extras);

// What a game's app has besides the game here (AppExtras.h), on the game's page: which platform it is to be played on, what a
// console's players do instead of Play, and the tools' tab.
class ExtrasView {
  public:
    ExtrasView(IAppControl &app, core::games::IAppFiles &files, const core::i18n::ITextCatalog &text) : app_(app), files_(files), text_(text) {}

    // Every frame, whatever is shown: a program that was asked to start and has come is started.
    void Follow();
    void BackToPc() { platform_ = Platform::Pc; }
    bool OnConsole(const core::games::AppExtras &extras) const { return Has(extras, platform_) && platform_ != Platform::Pc; }
    // The platforms to choose from, a line of pills; its height. enabled false: as it is until the game or its setup ends.
    float Platforms(kit::Ui &ui, const core::games::AppExtras &extras, bool enabled, uint32_t accent, float x0, float y);
    // In the place of the bar with Play, for the console chosen; its height.
    float ConsoleBar(kit::Ui &ui, const core::games::AppExtras &extras, core::games::Platform system, uint32_t accent, float x0, float y, float x1);
    // facts: where the tools that came with the game are; setting_up: its files are being changed, so none of them starts.
    float Tools(kit::Ui &ui, const core::games::AppExtras &extras, core::games::Platform system, const core::games::InstallFacts &facts, bool setting_up,
                uint32_t accent, float x0, float y, float x1);

  private:
    enum class Platform { Pc, Switch, Ps5 };
    static bool Has(const core::games::AppExtras &extras, Platform p);
    struct Inside { // a tool that came with the game
        bool is = false, enabled = false;
        std::filesystem::path program; // "": not there (yet)
    };
    float Tool(kit::Ui &ui, const core::games::AppFile &file, const core::games::AppTool &tool, const Inside &inside, uint32_t accent, float x0, float y, float x1);
    void Start(const core::games::AppFile &file);
    // Why its download or its start failed; "" neither did.
    std::string Problem(const core::games::AppFile &file, const std::string &name) const;

    IAppControl &app_;
    core::games::IAppFiles &files_;
    const core::i18n::ITextCatalog &text_;
    Platform platform_ = Platform::Pc;
    core::games::AppFile starting_;    // comes, and starts then; app "": none
    std::string not_started_;          // app/id of the one that would not start
};

} // namespace infinity::ui