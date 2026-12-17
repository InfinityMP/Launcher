#pragma once

#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// Add a game: Infinity's games, each with how to get it (install it, Recomp Launcher's, a folder the player has).
// The game lands on Home and its page opens, where what it still needs is set up.
class AddGamePage final : public IPage {
  public:
    static constexpr std::string_view kId = "addgame";

    AddGamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
                const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { games_.Refresh(); }
    void Frame(kit::Ui &ui) override;

  private:
    void AskHow(kit::Ui &ui, const core::games::GameDescriptor &game);
    void Answer(kit::Ui &ui);
    void Opened(const std::string &game_id);
    void ShowError(kit::Ui &ui, const std::string &code, const std::string &detail);

    INavigator &navigator_;
    IAppControl &app_;
    core::games::IGameService &games_;
    IGameArt &art_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    std::string asking_;                 // the game the "how" modal is for
    std::vector<int> how_;               // the modal's choices: 0 install, 1 Recomp Launcher's, 2 a folder
};

} // namespace infinity::ui
