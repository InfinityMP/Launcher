#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "core/identity/Friends.h"
#include "core/identity/SignIn.h"
#include "core/online/PlayerProfiles.h"
#include "core/online/PlayerReports.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/AccountMenu.h"
#include "ui/pages/GamePages.h"
#include "ui/pages/ProfileGamesView.h"

namespace infinity::ui {

// A player's profile, as Steam's and a console's: a band across the page on Infinity's backdrop, dark in either theme,
// with their avatar in a ring of the backdrop's colours, their gamertag and what they do now (the game they play,
// online, offline), their counts in glass tiles at the right and under them what can be done: add or remove them as a
// friend and report them, or for the player's own profile their account. Under the band their games (a card each, see
// ProfileGamesView) and their friends beside them (each opening their own profile); the two stack on a narrow window.
// The player is GameSelection::player when the page opens ("" the signed-in one); the numbers are the portal's.
class ProfilePage final : public IPage {
  public:
    static constexpr std::string_view kId = "profile";

    ProfilePage(INavigator &navigator, core::online::IPlayerProfiles &profiles, core::online::IPlayerReports &reports,
                core::identity::IFriends &friends, core::identity::ISignIn &signin, core::games::IGameService &games, IGameArt &art,
                IBrandArt &brand, IRemotePictures &pictures, GameSelection &selection, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { profiles_.Refresh(name_); }
    void Frame(kit::Ui &ui) override;

  private:
    // Where the player stands with them, the friends list's word first (the profile's when it is not online).
    enum class Tie { None, Friend, Asked, Wants }; // Asked: the player's request waits; Wants: theirs does
    enum class FriendAct { None, Request, Accept, Cancel, Remove };

    void Problem(kit::Ui &ui, const core::online::ProfileSnapshot &s);
    const kit::Palette &Dark(const kit::Ui &ui); // the dark palette at the theme's contrast: the band's
    float Band(kit::Ui &ui, const core::online::Profile &p, float top, float x0, float x1);
    float Avatar(kit::Ui &ui, const core::online::Profile &p, float x0, float cy); // its right
    void Identity(kit::Ui &ui, const core::online::Profile &p, float x0, float cy, float x1);
    float Side(kit::Ui &ui, const core::online::Profile &p, float cy, float x1);    // the tiles and the actions: their left
    float Body(kit::Ui &ui, const core::online::Profile &p, float x0, float y, float x1);
    float Friends(kit::Ui &ui, const core::online::Profile &p, float x0, float y, float x1, float most);
    float FriendRow(kit::Ui &ui, const core::online::ProfileFriend &f, float x0, float y, float x1);
    Tie TieWith(const core::online::Profile &p) const;
    void OnFriendButton(kit::Ui &ui, const core::online::Profile &p, Tie tie);
    void Act(FriendAct act, const std::string &name);
    void Modals(kit::Ui &ui);
    void Outcomes(kit::Ui &ui); // the friend action's and the report's, as toasts
    std::string FriendError(const std::string &code) const;
    void Open(const std::string &player); // another player's profile, over this one

    INavigator &navigator_;
    core::online::IPlayerProfiles &profiles_;
    core::online::IPlayerReports &reports_;
    core::identity::IFriends &friends_;
    core::identity::ISignIn &signin_;
    core::games::IGameService &games_;
    IGameArt &art_;
    IBrandArt &brand_;
    IRemotePictures &pictures_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    ProfileGamesView games_view_;
    AccountMenu account_;
    std::string name_;          // whose profile ("" the signed-in player's)
    uint64_t refreshed_at_ = 0; // asked again every minute while open
    bool account_opened_ = false; // a Sign out from here goes back to the welcome page

    // the friend action on its way: which, on whom, and the count of ended actions that says it ended
    FriendAct act_ = FriendAct::None;
    std::string act_on_;
    uint64_t act_ends_at_ = 0;
    // the report on its way (ticket 0: none), and on whom
    uint64_t report_ticket_ = 0;
    std::string reported_;
    std::string modal_name_; // whom the open modal (Remove, Report) is about

    std::optional<kit::Palette> dark_;
    kit::Contrast dark_contrast_ = kit::Contrast::Normal;
};

} // namespace infinity::ui
