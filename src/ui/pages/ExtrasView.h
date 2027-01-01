#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/games/AppExtras.h"
#include "core/games/AppFiles.h"
#include "core/games/InstallInspector.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/PortalApi.h"
#include "core/update/LatestReleases.h"
#include "ui/nav/Navigator.h"

namespace kit {
class Ui;
}

namespace infinity::ui {

// "Cross-play with Nintendo Switch, PlayStation 5"; "" for an app on no console (or null).
std::string CrossPlayTip(const core::i18n::ITextCatalog &text, const core::games::AppExtras *extras);

// A console: its name, the same in every language, and its solid icon; both "" for the PC.
struct ConsoleLook {
    const char *name = "", *icon = "";
};
ConsoleLook LookOf(core::online::PlaysOn on);

// What a game's app has besides the game here (AppExtras.h), on the game's page: which platform it is to be played on, what a
// console's players do instead of Play, and the tools' tab.
class ExtrasView {
  public:
    ExtrasView(IAppControl &app, core::games::IAppFiles &files, core::update::ILatestReleases &releases, const core::i18n::ITextCatalog &text)
        : app_(app), files_(files), releases_(releases), text_(text) {}

    // The PlayStation 5 program that was downloaded here, and whether the latest release has another.
    struct Ps5Program {
        core::games::AppFile file;
        std::string name, version;         // its file's name; its release's version
        std::string newer;                 // the version of the one to get instead; "": none, as far as is known
        core::update::AskPhase asked = core::update::AskPhase::Idle;
        bool coming = false, able = false; // able: nothing is being downloaded
        std::string progress, problem;     // while it comes; why the last try failed
    };
    // Nothing until it was downloaded. Asks for the latest release, once.
    std::optional<Ps5Program> Ps5(const core::games::AppExtras &extras, core::games::Platform system);
    void AskPs5(const Ps5Program &p) { releases_.Ask(p.file.repo, true); }
    void UpdatePs5(const Ps5Program &p) { Get(p.file, false); }
    void Stop(); // the console's program does not come after all

    // Every frame, whatever is shown: the console's program, once it has come, is started if that was asked.
    void Follow();
    void BackToPc() { platform_ = Platform::Pc; }
    bool OnConsole(const core::games::AppExtras &extras) const { return Has(extras, platform_) && platform_ != Platform::Pc; }
    // The platforms to choose from, a line of pills, and which of them has its own matches; its height. enabled false: as it is until the game or its setup ends.
    // ps5_update: the PlayStation 5 program has one, which its pill tells.
    float Platforms(kit::Ui &ui, const core::games::AppExtras &extras, bool enabled, bool ps5_update, uint32_t accent, float x0, float y, float x1);
    // In the place of the bar with Play, for the console chosen; its height.
    float ConsoleBar(kit::Ui &ui, const core::games::AppExtras &extras, core::games::Platform system, bool ps5_update, uint32_t accent, float x0, float y,
                     float x1);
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
    void Get(const core::games::AppFile &file, bool start); // the console's program
    // Why its download or its start failed; "" neither did.
    std::string Problem(const core::games::AppFile &file, const std::string &name) const;
    std::string UpdateText() const; // that the PlayStation 5 program has one, and where it is taken

    IAppControl &app_;
    core::games::IAppFiles &files_;
    core::update::ILatestReleases &releases_;
    const core::i18n::ITextCatalog &text_;
    Platform platform_ = Platform::Pc;
    core::games::AppFile coming_;      // the console's program that comes; app "": none
    bool start_ = false;               // and starts then
    std::string not_started_;          // app/id of the one that would not start
};

} // namespace infinity::ui
