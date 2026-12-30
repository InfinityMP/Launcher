#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "core/games/GameService.h"
#include "core/games/SteamGridDb.h"
#include "core/i18n/TextCatalog.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/nav/Pictures.h"
#include "ui/pages/ArtPicker.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// A recomp that is not Infinity's, added by the player: its folder, the program that starts it and the arguments it is started
// with, its name, its pictures from SteamGridDB and its colour, with how it will look beside them. Then it is a game like the
// others. The same page changes one that is there (GameSelection::own_game).
class OwnGamePage final : public IPage {
  public:
    static constexpr std::string_view kId = "owngame";

    OwnGamePage(IAppControl &app, core::games::IGameService &games, IGameArt &art, core::games::SteamGridDb &source, IRemotePictures &pictures,
                IArtDownloads &downloads, GameSelection &selection, const core::i18n::ITextCatalog &text);

    std::string_view Id() const override { return kId; }
    void OnEnter() override;
    void OnLeave() override;
    void Frame(kit::Ui &ui) override;
    bool OnBack() override;

  private:
    using Part = core::games::ArtPart;
    void TakePicked();
    void LookAtFolder();        // what the recomp in it says of itself, and whether Infinity has it
    void Guide();               // the program and arguments its manifest says
    void Choose(const ArtPicker::Choice &choice);
    float Form(kit::Ui &ui, float x0, float y, float x1);
    float Colours(kit::Ui &ui, float x0, float y, float x1);
    void Preview(kit::Ui &ui, float x0, float y, float x1);
    Picture Shown(Part part); // the one chosen here, else the one it has
    bool Has(Part part) const { return chosen_.contains(part) || (had_.contains(part) && !removed_.contains(part)); }
    uint32_t Accent() const;  // 0xFFRRGGBB
    std::string WhyNot() const; // it cannot be kept now
    void Save();
    void Keep(core::games::OwnArt art);
    std::string ErrorText(const std::string &error) const;

    IAppControl &app_;
    core::games::IGameService &games_;
    IGameArt &art_;
    IRemotePictures &pictures_;
    IArtDownloads &downloads_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    ArtPicker picker_;
    core::games::OwnGame game_;
    std::optional<core::games::RecompManifest> manifest_; // its folder's
    std::string infinity_;                               // the game of Infinity's that folder holds, not on Home yet
    std::string arguments_;                              // as a line
    std::map<Part, core::games::ArtPicture> chosen_;     // picked here
    std::map<Part, bool> had_, removed_;                 // it came with; taken away here
    bool own_colour_ = false;                            // the player chose it: a cover's does not take its place
    bool saving_ = false;
    std::string error_;
    std::string focus_;                                  // what the next frame of the form puts the focus on
};

} // namespace infinity::ui
