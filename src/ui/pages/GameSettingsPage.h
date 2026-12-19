#pragma once

#include <map>
#include <optional>
#include <string>

#include "core/games/GameService.h"
#include "core/games/GameSettings.h"
#include "core/i18n/GameTexts.h"
#include "core/i18n/TextCatalog.h"
#include "ui/nav/Navigator.h"
#include "ui/nav/Page.h"
#include "ui/pages/BindingsView.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// A game's settings, as its recomplauncher.json lists them: the same page for every game. Each change is written to
// the recomp's own file at once.
class GameSettingsPage final : public IPage {
  public:
    static constexpr std::string_view kId = "gamesettings";

    // game_texts: each game's own words (its settings' labels, helps, choices, categories) in the player's language.
    GameSettingsPage(core::games::IGameService &games, GameSelection &selection, const core::i18n::ITextCatalog &text,
                     const core::i18n::IGameTexts &game_texts, IInputCapture &input);

    std::string_view Id() const override { return kId; }
    void OnEnter() override;
    void OnLeave() override { bindings_.Cancel(); }
    void Frame(kit::Ui &ui) override;

  private:
    core::games::IGameService &games_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    const core::i18n::IGameTexts &game_texts_;
    std::optional<core::games::GameSettings> settings_;
    std::string name_, error_;
    std::string game_id_; // the catalog's id of the game shown ("mkw"): its own texts' folder
    std::string shown_game_; // the game the category below is of
    int category_ = 0;
    BindingsView bindings_; // the category of the keys and buttons
    bool advanced_ = false;
    std::map<std::string, float> slides_; // a slider's value while the player moves it
};

} // namespace infinity::ui
