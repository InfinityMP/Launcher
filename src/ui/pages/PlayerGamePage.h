#pragma once

#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/PlayerProfiles.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// One player's stats in one game, opened from the game's card on their profile: who they are over the game's picture,
// their leaderboard place, and their time on each track they have one on, fastest first (a fighting game: their
// mastery on each fighter, the most points first; a game whose own server keeps careers: their place on each of its
// leaderboards and whatever else it tells of them). The player and the game are
// GameSelection::player and stats_game when the page opens; the numbers come with the player's profile.
class PlayerGamePage final : public IPage {
  public:
    static constexpr std::string_view kId = "playergame";

    PlayerGamePage(INavigator &navigator, core::online::IPlayerProfiles &profiles, core::games::IGameService &games, IGameArt &art,
                   IRemotePictures &pictures, GameSelection &selection, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { profiles_.Refresh(name_); }
    void Frame(kit::Ui &ui) override;

  private:
    float Band(kit::Ui &ui, const core::online::Profile &p, const core::online::GameStats &s, uint32_t accent, float y, float x0, float x1);
    float Tracks(kit::Ui &ui, const core::online::Profile &p, const core::online::GameStats &s, float x0, float y, float x1);
    float Places(kit::Ui &ui, const core::online::Career &c, uint32_t accent, float x0, float y, float x1);
    float Facts(kit::Ui &ui, const core::online::Career &c, float x0, float y, float x1);
    float Fighters(kit::Ui &ui, const core::online::Profile &p, const core::online::GameStats &s, uint32_t accent, float x0, float y, float x1);

    INavigator &navigator_;
    core::online::IPlayerProfiles &profiles_;
    core::games::IGameService &games_;
    IGameArt &art_;
    IRemotePictures &pictures_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    std::string name_, game_; // whose ("" the signed-in player's); the portal's id of the game
};

} // namespace infinity::ui