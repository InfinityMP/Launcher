#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/mods/ModJob.h"
#include "core/mods/ModSource.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/GetModsView.h"

namespace infinity::ui {

// A game page's Mods tab (after mkw-recomp's Mods and Get Mods pages): the installed mods (each switched on or off in
// the recomp's own list, removed once the player says so; Infinity's online mod always on and never removed here; a
// mod's archive installed from the disk), then, for a game a mod site knows, the site's mods (GetModsView). One mod is
// installed at a time; its progress, and what it needs to know (which of an archive's mods, whether to replace the one
// there), are asked in modals. Nothing changes while the game is playing or being set up.
class ModsView {
  public:
    ModsView(IAppControl &app, core::games::IGameService &games, core::mods::IModManager &mods, core::mods::IModSource &source,
             IRemotePictures &pictures, const core::i18n::ITextCatalog &text);

    // The game's mods as its folder is now (another game: no mod's page open).
    void Show(const std::string &game_id);
    // The tab's content, in the page that scrolls at (x0, y): its height.
    float Flow(kit::Ui &ui, float x0, float y, float x1, std::vector<kit::Hint> &hints);
    // What opens over the page (a mod's details or page, the install's progress and questions), after its scroll.
    void Overlays(kit::Ui &ui, std::vector<kit::Hint> &hints);
    // Back closes what is open over the page: true when there was something.
    bool Back();
    bool DrawerOpen() const { return !open_.empty() || get_.DrawerOpen(); }

  private:
    void Look();
    float Installed(kit::Ui &ui, float x0, float y, float x1, bool busy, std::vector<kit::Hint> &hints);
    void Details(kit::Ui &ui, bool busy);
    void Switch(const core::mods::InstalledMod &mod, bool on);
    void InstallPicked(const std::string &path);
    // The install under way and how it ended: its progress, then a toast, or a question, or what went wrong.
    void Job(kit::Ui &ui);
    void Failed(kit::Ui &ui, const core::mods::InstallOutcome &outcome);

    IAppControl &app_;
    core::games::IGameService &games_;
    core::mods::IModManager &mods_;
    const core::i18n::ITextCatalog &text_;
    GetModsView get_;
    std::string game_id_, game_name_;
    std::optional<core::mods::GameMods> game_;
    std::vector<core::mods::InstalledMod> list_;
    std::string open_;               // the installed mod whose details are open ("": none)
    std::string error_;              // what went wrong with the last change
    bool answered_ = false;          // the finished install was answered (a toast, a question)
    std::vector<std::string> variants_; // the archive's mods the player is asked to pick from
};

} // namespace infinity::ui
