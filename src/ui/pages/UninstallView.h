#pragma once

#include <string>
#include <vector>

#include "core/games/GameService.h"
#include "core/i18n/TextCatalog.h"
#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// Uninstalling a game, over the page that asks for it: a switch for each thing that may go (the game's files, its saves, its
// settings, the file the setup was given). Only the files of an install of Infinity's are on to begin with; with none on, the
// game only leaves Home. A switch that cannot be used says why.
class UninstallView {
  public:
    UninstallView(core::games::IGameService &games, const core::i18n::ITextCatalog &text);

    void Open(const std::string &game_id);
    bool IsOpen() const { return !game_id_.empty(); }
    // Back: closes it. true when it was open.
    bool Back();
    // Draws it while it is open, its hints added to hints. true the frame the game was uninstalled.
    bool Frame(kit::Ui &ui, std::vector<kit::Hint> &hints);

  private:
    float Content(kit::Ui &ui, const core::games::UninstallPreview &p, float x0, float y, float x1);
    void Buttons(kit::Ui &ui, const core::games::UninstallPreview &p, float y, float x1);
    void Close();
    void ShowError(kit::Ui &ui, const std::string &code, const std::string &detail);

    core::games::IGameService &games_;
    const core::i18n::ITextCatalog &text_;
    std::string game_id_, game_name_;           // the game it is open for ("" closed), its name
    bool listed_ = false;                       // it is on Home (else only files are left of it)
    core::games::UninstallPreview preview_;    // read when it opened
    core::games::UninstallChoices choices_;
    bool uninstall_ = false; // the Uninstall button was pressed this frame
    float height_ = 760;     // what the content took last frame: the card's height
};

} // namespace infinity::ui
