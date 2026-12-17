#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/i18n/TextCatalog.h"
#include "core/mods/ModJob.h"
#include "core/mods/ModSource.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Pictures.h"

namespace infinity::ui {

// The Mods tab's Get mods part (after mkw-recomp's Get Mods page): a mod site's mods for the game (GameBanana),
// searched with the on-screen keyboard or listed in an order, as cards with their picture, author, likes and views, a
// page of them at a time. A card opens the mod's page in a drawer: its pictures, details, description and files; a file
// the site's scan passed, in a format the game's installer takes, is downloaded, checked and installed from there.
// A mature mod's pictures stay hidden until the player asks for them (Y).
class GetModsView {
  public:
    GetModsView(core::mods::IModSource &source, core::mods::IModManager &mods, IRemotePictures &pictures, IAppControl &app,
                const core::i18n::ITextCatalog &text);

    // The game shown (its id on the site): another one starts from its first page, its mod's page closed.
    void Show(int game, const std::string &game_name);
    // The search and the cards, in the page that scrolls at (x0, y): their height.
    float Flow(kit::Ui &ui, float x0, float y, float x1);
    // The mod's page over the page, and the questions it asks. busy: nothing may be installed now.
    void Overlays(kit::Ui &ui, const core::mods::GameMods &game, bool busy, std::vector<kit::Hint> &hints);
    // Back closes the mod's page: true when there was one.
    bool Back();
    bool DrawerOpen() const { return open_.has_value(); }

  private:
    float Grid(kit::Ui &ui, const core::mods::ModList &list, float x0, float y, float x1);
    void Drawer(kit::Ui &ui, const core::mods::GameMods &game, bool busy, std::vector<kit::Hint> &hints);
    float Files(kit::Ui &ui, const core::mods::ModDetail &d, const core::mods::GameMods &game, bool busy, float x0, float y, float x1);
    void Install(const core::mods::GameMods &game);
    // A card's or a page's picture: hidden for a mature mod until asked for.
    Picture Shown(const std::string &url, bool mature);
    void List();

    core::mods::IModSource &source_;
    core::mods::IModManager &mods_;
    IRemotePictures &pictures_;
    IAppControl &app_;
    const core::i18n::ITextCatalog &text_;
    core::mods::ModQuery query_, asked_; // what is shown, and what the site was asked last
    std::string game_name_;
    std::string search_;
    int sort_ = 0;
    bool mature_ = false;                     // mature mods' pictures shown
    bool any_mature_ = false;                 // a card shown is a mature mod's
    std::optional<core::mods::ModCard> open_; // the mod whose page is open
    core::mods::ModDetail asked_mod_;         // the install the question is about
    core::mods::ModFile asked_file_;
};

} // namespace infinity::ui
