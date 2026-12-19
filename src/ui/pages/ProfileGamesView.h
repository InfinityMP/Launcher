#pragma once

#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/PlayerProfiles.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/Navigator.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// The launcher's game for the portal's id ("mkwmp"); null when the launcher has none.
const core::games::GameDescriptor *PortalGame(core::games::IGameService &games, const std::string &portal_game);
// A player's place, VR and races in a game: label over value, side by side from x0, as many as fit before x1 (88 high).
void DrawPlace(kit::Ui &ui, const core::i18n::ITextCatalog &text, const core::online::GameStats &s, uint32_t accent, float x0, float y, float x1);

// A profile's Games column: a card per game the player has numbers in, one to a row, as a showcase: the game's
// picture, its name and numbers (leaderboard place, VR and races; a ranked game's grade, points and record per mode
// this month), its banner fading in at the card's right. A card opens the player's stats
// in the game when it has track records (PlayerGamePage), else its leaderboard when it is on Home.
class ProfileGamesView {
  public:
    ProfileGamesView(INavigator &navigator, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
                     const core::i18n::ITextCatalog &text)
        : navigator_(navigator), games_(games), art_(art), selection_(selection), text_(text) {}

    // The column from x0 to x1 with its top at y: its height.
    float Draw(kit::Ui &ui, const core::online::Profile &p, float x0, float y, float x1);

  private:
    std::string MonthName(const std::string &month) const; // "2026-12": "December 2026"
    float CardHeight(const core::online::GameNumbers &g) const;
    void Card(kit::Ui &ui, const core::online::GameNumbers &g, float x0, float y, float x1, float height);
    // the game's square picture, or its colour with its initials
    void Thumb(kit::Ui &ui, const core::games::GameDescriptor *game, const std::string &title, uint32_t accent, float x, float y);
    float RankedRow(kit::Ui &ui, const core::online::RankedMode &m, float x0, float y, float x1);

    INavigator &navigator_;
    core::games::IGameService &games_;
    IGameArt &art_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    std::string player_; // whose profile is drawn ("" the signed-in player's)
};

} // namespace infinity::ui
