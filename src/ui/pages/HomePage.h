#pragma once

#include "core/i18n/TextCatalog.h"
#include "core/games/GameService.h"
#include "core/identity/SignIn.h"
#include "ui/pages/AccountMenu.h"
#include "ui/pages/FriendsPanel.h"
#include "ui/pages/GamePages.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Shell.h"

namespace infinity::ui {

// Home: the player's games as tiles, "Add a game", and the dock (Settings, Full Screen, Quit), Friends from its hint (Y).
class HomePage final : public IPage {
  public:
    static constexpr std::string_view kId = "home";

    HomePage(INavigator &navigator, IAppControl &app, core::identity::ISignIn &signin, core::games::IGameService &games,
             IGameArt &art, ShellServices shell, GameSelection &selection, core::identity::IFriends &friends,
             const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override { games_.Refresh(); }
    void Frame(kit::Ui &ui) override;
    bool OnBack() override { return true; } // Home is the bottom of the stack: Back does nothing here

  private:
    void TopBar(kit::Ui &ui);
    void Library(kit::Ui &ui, float top);
    void Dock(kit::Ui &ui, float y);
    void Account(kit::Ui &ui, float x1, float cy);
    float Device(kit::Ui &ui, float x1, float cy); // the network and the battery, right to left from x1: their left
    float Links(kit::Ui &ui, float x1, float cy);  // Discord and GitHub, right to left from x1: their left
    float Update(kit::Ui &ui, float x1, float cy); // the launcher's update, when there is one: its left (x1 when none)
    void ComingSoon(kit::Ui &ui, std::string_view what);
    void OpenProfile(const std::string &player); // "" the player's own

    INavigator &navigator_;
    IAppControl &app_;
    bool privacy_offered_ = false;
    core::identity::ISignIn &signin_;
    core::games::IGameService &games_;
    IGameArt &art_;
    ShellServices shell_;
    GameSelection &selection_;
    FriendsPanel friends_;
    AccountMenu account_;       // the account button's modal
    bool show_friends_ = false; // the sidebar, opened from its hint (Y)
    uint64_t seen_setup_ = 0;
    const core::i18n::ITextCatalog &text_;
};

} // namespace infinity::ui
