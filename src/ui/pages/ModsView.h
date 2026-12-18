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

// A game page's Mods tab (after mkw-recomp's Mods and Get Mods pages), in two sub-tabs for a game a mod site knows
// (Select, or the focus on one, shows the other): Search, the site's mods (GetModsView), and My mods, the installed
// ones (each switched on or off in the recomp's own list, every one at once, removed once the player says so;
// Infinity's online mod always on and never touched here; a mod's archive installed from the disk). My mods first when
// the player has mods of their own, else Search; the one chosen stays while the game is the one shown. One mod is
// installed at a time; its progress, and what it needs to know (which of an archive's mods, whether to replace the one
// there), are asked in modals. Nothing changes while the game is playing or being set up.
class ModsView {
  public:
    ModsView(IAppControl &app, core::games::IGameService &games, core::mods::IModManager &mods, core::mods::IModSource &source,
             IRemotePictures &pictures, const core::i18n::ITextCatalog &text);

    // The game's mods as its folder is now (another game: no mod's page open, the sub-tab picked again).
    void Show(const std::string &game_id);
    // The tab's content, in the page that scrolls at (x0, y), the sub-tab shown in the game's accent: its height.
    float Flow(kit::Ui &ui, float x0, float y, float x1, uint32_t accent, std::vector<kit::Hint> &hints);
    // What opens over the page (a mod's details or page, the install's progress and questions), after its scroll.
    void Overlays(kit::Ui &ui, std::vector<kit::Hint> &hints);
    // Back closes what is open over the page: true when there was something.
    bool Back();
    bool DrawerOpen() const { return !open_.empty() || get_.DrawerOpen(); }

  private:
    enum class Pane { Search, Mine };

    void Look();
    // the folder changed: read again at the next frame's start, never while a frame draws from what was read
    void Stale() { stale_ = true; }
    bool Theirs() const; // the player has a mod besides ours
    float Mine(kit::Ui &ui, float x0, float y, float x1, bool busy, std::vector<kit::Hint> &hints);
    float Bar(kit::Ui &ui, float x0, float y, float x1, bool busy);
    void Details(kit::Ui &ui, bool busy);
    void Switch(const core::mods::InstalledMod &mod, bool on);
    void SwitchAll(bool on);
    void PickArchive();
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
    bool stale_ = false;
    std::optional<Pane> pane_;       // the sub-tab shown (none: picked when drawn)
    std::string open_;               // the installed mod whose details are open ("": none)
    std::string error_;              // what went wrong with the last change
    bool answered_ = false;          // the finished install was answered (a toast, a question)
    std::vector<std::string> variants_; // the archive's mods the player is asked to pick from
};

} // namespace infinity::ui
