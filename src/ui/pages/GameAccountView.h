#pragma once

#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/Navigator.h"

namespace infinity::ui {

// The account of another service a game plays online with (IGameService::AccountOf), on the game's page: who is signed in, signing in
// through the browser, and out.
class GameAccountView {
  public:
    GameAccountView(IAppControl &app, core::games::IGameService &games, const core::i18n::ITextCatalog &text) : app_(app), games_(games), text_(text) {}

    // Its height; 0: the game plays with the player's Infinity account.
    float Draw(kit::Ui &ui, const std::string &game_id, float x0, float y, float x1);

  private:
    void SignIn(core::games::IGameAccount &account);

    IAppControl &app_;
    core::games::IGameService &games_;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui