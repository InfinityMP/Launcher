#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/games/GameService.h"
#include "core/games/NewGames.h"
#include "core/i18n/GameTexts.h"
#include "core/i18n/TextCatalog.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/Navigator.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// "New game added to the Infinity Library!", over Home, a column as high as the window: each game the player
// has not heard of, one after the other. At the left its art, lit from behind over its blurred cover; at the right what
// it is, whose project it is, and the way to Add a game, where the new ones are marked.
class NewGameView {
  public:
    NewGameView(INavigator &navigator, core::games::IGameService &games, core::games::INewGames &new_games, const core::i18n::IGameTexts &game_texts,
                IGameArt &art, GameSelection &selection, const core::i18n::ITextCatalog &text);

    // Opens it when there are games to announce.
    void Offer(kit::Ui &ui);
    bool IsOpen() const { return at_ < queue_.size(); }
    // Back: Not now. true when it was open.
    bool Back();
    // Draws it while it is open, over all of the page (its hint bar too: it has its own hints).
    void Frame(kit::Ui &ui);

  private:
    void Picture(kit::Ui &ui, const core::games::GameDescriptor &game, const kit::Rect &r);
    void Words(kit::Ui &ui, const core::games::GameDescriptor &game, const kit::Rect &r);
    void NotNow();
    void TakeMeThere();

    INavigator &navigator_;
    core::games::IGameService &games_;
    core::games::INewGames &new_games_;
    const core::i18n::IGameTexts &game_texts_;
    IGameArt &art_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    std::vector<std::string> queue_; // the games to announce, the one shown at at_; past its end: closed
    size_t at_ = 0;
    uint64_t opened_ = 0;            // when the column came
    uint64_t shown_ = 0;             // when this game's content did
    uint64_t leaving_ = 0;           // when it was answered (0: not yet): it fades, then the next one comes
    bool answered_ = false;          // Not now, this frame
};

} // namespace infinity::ui
