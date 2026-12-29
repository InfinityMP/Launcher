#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/games/GameService.h"
#include "core/games/GameShelf.h"
#include "core/games/NewGames.h"
#include "core/i18n/GameTexts.h"
#include "core/i18n/TextCatalog.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/pages/GamePages.h"
#include "ui/pages/UninstallView.h"

namespace infinity::ui {

// Add a game: Infinity's games as box art, a search over them, Recomp Launcher's installs to set up first, then the
// games not installed, then the installed ones; before them all the new ones, lit and marked, and after them those coming
// soon, dimmed (what they are, nothing more). A game not on Home is added (with one of its online mods when it has several;
// install it, Recomp Launcher's, a folder the player has) and its page opens, where what it still needs is set up; an installed one offers to be uninstalled.
// A game in beta says so on its card.
class AddGamePage final : public IPage {
  public:
    static constexpr std::string_view kId = "addgame";

    AddGamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, const core::games::IGameCatalog &soon,
                const core::games::INewGames &new_games, IGameArt &art, const core::i18n::IGameTexts &game_texts, GameSelection &selection,
                const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { games_.Refresh(); }
    void Frame(kit::Ui &ui) override;
    bool OnBack() override { return uninstall_.Back(); }

  private:
    bool IsNew(const core::games::ShelfItem &item) const; // came with a newer library, and is not on Home yet
    float Search(kit::Ui &ui, float x0, float y, float x1);
    // The cards, cols across from y; their height.
    float Grid(kit::Ui &ui, const std::vector<core::games::ShelfItem> &items, const std::vector<const core::games::GameDescriptor *> &soon, float x0,
               float y, float x1);
    void Pick(kit::Ui &ui, const core::games::ShelfItem &item);
    void TellSoon(kit::Ui &ui, const core::games::GameDescriptor &game);
    void AskMod(kit::Ui &ui, const core::games::GameDescriptor &game); // which of its online mods, when it has several
    void UseApp(kit::Ui &ui, const std::string &app); // the one chosen there; a community mod is asked about first
    std::string WhyBusy() const; // why the library cannot be put together again now
    void AskHow(kit::Ui &ui, const core::games::GameDescriptor &game);
    void AskSetUp(kit::Ui &ui, const core::games::GameDescriptor &game);
    void Answer(kit::Ui &ui);
    void Opened(const std::string &game_id);
    void ShowError(kit::Ui &ui, const std::string &code, const std::string &detail);

    INavigator &navigator_;
    IAppControl &app_;
    core::games::IGameService &games_;
    const core::games::IGameCatalog &soon_;
    const core::games::INewGames &new_games_;
    IGameArt &art_;
    const core::i18n::IGameTexts &game_texts_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    UninstallView uninstall_;
    std::string search_;                 // what the search field holds
    std::string asking_;                 // the game the "how" modal is for
    std::optional<core::games::CommunityApp> community_; // the community mod being asked about
    std::vector<int> how_;               // the modal's choices: 0 install, 1 Recomp Launcher's, 2 a folder, 3 delete what is left of it
};

} // namespace infinity::ui
