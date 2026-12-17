#pragma once

#include <cstdint>
#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/online/PlayerProfiles.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// A player's profile, as a store's: a band with their avatar, gamertag and what they play now; a card per game they
// have numbers in (leaderboard place, VR and races; a ranked game's grade, points and record per mode this month);
// then their friends, each opening their own profile. The player is GameSelection::player when the page opens ("" the
// signed-in one); the numbers are the portal's (IPlayerProfiles).
class ProfilePage final : public IPage {
  public:
    static constexpr std::string_view kId = "profile";

    ProfilePage(INavigator &navigator, core::online::IPlayerProfiles &profiles, core::games::IGameService &games, IGameArt &art,
                IRemotePictures &pictures, GameSelection &selection, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { profiles_.Refresh(name_); }
    void Frame(kit::Ui &ui) override;

  private:
    // the launcher's game for the portal's id ("mkwmp"); null when the launcher has none
    const core::games::GameDescriptor *GameOf(const std::string &portal_game) const;
    std::string MonthName(const std::string &month) const; // "2026-12": "December 2026"
    void Problem(kit::Ui &ui, const core::online::ProfileSnapshot &s);
    float Header(kit::Ui &ui, const core::online::Profile &p, size_t games, float top, float x0, float x1);
    float Games(kit::Ui &ui, const core::online::Profile &p, float x0, float y, float x1);
    float CardHeight(const core::online::GameNumbers &g) const;
    void GameCard(kit::Ui &ui, const core::online::GameNumbers &g, bool first, float x0, float y, float x1, float height);
    float RankedRow(kit::Ui &ui, const core::online::RankedMode &m, float x0, float y, float x1);
    float Friends(kit::Ui &ui, const core::online::Profile &p, float x0, float y, float x1);
    void Open(const std::string &player); // another player's profile, over this one

    INavigator &navigator_;
    core::online::IPlayerProfiles &profiles_;
    core::games::IGameService &games_;
    IGameArt &art_;
    IRemotePictures &pictures_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    std::string name_;          // whose profile ("" the signed-in player's)
    uint64_t refreshed_at_ = 0; // asked again every minute while open
};

} // namespace infinity::ui
