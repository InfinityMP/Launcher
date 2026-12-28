#pragma once

#include "core/i18n/TextCatalog.h"
#include "core/games/GameService.h"
#include "core/identity/SignIn.h"
#include "ui/nav/HomeLayout.h"
#include "ui/pages/AccountMenu.h"
#include "ui/pages/FriendsPanel.h"
#include "ui/pages/GamePages.h"
#include "ui/pages/NewGameView.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Shell.h"

namespace infinity::ui {

// Home: the player's games and "Add a game" (big screen: a row of tiles; desktop: a grid of box art, switched from the top
// right corner), and the dock (Settings, Full Screen, Quit), Friends from its hint (Y).
class HomePage final : public IPage {
  public:
    static constexpr std::string_view kId = "home";

    HomePage(INavigator &navigator, IAppControl &app, core::identity::ISignIn &signin, core::games::IGameService &games,
             IGameArt &art, ShellServices shell, GameSelection &selection, core::identity::IFriends &friends,
             IHomeLayout &layout, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { games_.Refresh(); }
    void Frame(kit::Ui &ui) override;
    void OnLeave() override { PutCardsAway(); }
    bool OnBack() override { new_game_.Back(); return true; } // Home is the bottom of the stack: Back goes nowhere from here

  private:
    void TopBar(kit::Ui &ui);
    // a game on Home as both layouts show it; no game_id: "Add a game"
    struct Shelved {
        std::string stop, game_id, name, seed, state, badge, footer;
        Picture square, cover;
        float progress = -1;
        bool ready = false, alert = false;
        std::string crossplay; // with whom: the badge's tip ("": no badge)
    };

    std::vector<Shelved> Shelf();
    void Announce(kit::Ui &ui); // opens new_game_ when there is something to tell and nothing in its way
    bool Busy() const;          // a setup or a game runs
    void Open(const Shelved &s);
    void Library(kit::Ui &ui, float top, float bottom);
    void NoGames(kit::Ui &ui, float top);
    void Row(kit::Ui &ui, const std::vector<Shelved> &shelf, float top, float bottom);
    void Grid(kit::Ui &ui, const std::vector<Shelved> &shelf, float top, float bottom);
    void Dock(kit::Ui &ui, float y);
    void Account(kit::Ui &ui, float x1, float cy);
    float Device(kit::Ui &ui, float x1, float cy); // the network and the battery, right to left from x1: their left
    float Mode(kit::Ui &ui, float x1, float cy);   // the layout's switch, right to left from x1: its left
    float Update(kit::Ui &ui, float x1, float cy); // the launcher's update, when there is one: its left (x1 when none)
    void Offer(kit::Ui &ui, const core::update::UpdateSnapshot &u); // a newer version, asked about once
    void TakeLibrary(kit::Ui &ui);                                  // a newer game library: put in place when Home is idle
    void ComingSoon(kit::Ui &ui, std::string_view what);
    void OpenProfile(const std::string &player); // "" the player's own
    // The player's game a friend plays where it can be followed (on the SDK); null: none.
    const core::games::LibraryGame *GameOf(const core::identity::FriendEntry &f) const;
    void JoinFriend(const core::identity::FriendEntry &f);
    const core::games::LibraryGame *GameOf(const core::identity::Invitation &inv) const; // the player's game it is to; null: none
    void Answer(const core::identity::Invitation &inv);
    void Invitations(kit::Ui &ui); // a card for each that comes
    void PutCardsAway();

    INavigator &navigator_;
    IAppControl &app_;
    bool privacy_offered_ = false;
    core::identity::ISignIn &signin_;
    core::games::IGameService &games_;
    IGameArt &art_;
    ShellServices shell_;
    GameSelection &selection_;
    NewGameView new_game_;      // the games that came with a newer library, announced
    uint64_t since_ = 0;        // when Home was first drawn
    FriendsPanel friends_;
    AccountMenu account_;       // the account button's modal
    bool show_friends_ = false; // the sidebar, opened from its hint (Y)
    uint64_t told_ = 0;         // when the latest invitation shown was sent
    std::vector<std::string> shown_; // the invitations' cards, and where they are
    kit::ToastStack *toasts_ = nullptr;
    std::string offered_;       // the version the start offer asked about
    uint64_t seen_setup_ = 0;
    int row_focus_ = 0; // the game the row last had the focus on: where it stays while the focus is elsewhere
    IHomeLayout &layout_;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui
