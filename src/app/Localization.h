#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/i18n/GameTexts.h"
#include "core/i18n/Languages.h"
#include "core/i18n/Scripts.h"
#include "core/settings/Settings.h"
#include "ui/kit/widgets/kit.h"
#include "ui/nav/Languages.h"

namespace infinity::app {

// The launcher's language: the built-in catalogs, the player's choice (kept in settings.json) or the computer's, the
// script drawn otherwise than written (Arabic, joined) and the fonts each script needs merged into Nunito (the
// embedded Arabic one, the system's CJK or Thai font).
class Localization final : public ui::ILanguages {
  public:
    // settings: where the choice is kept ("language"). INFINITY_LANG, when set, wins over both (screenshots, tests).
    // games: the games' own words (none where no game is shown).
    explicit Localization(core::settings::ISettings &settings, std::vector<core::i18n::GameTextFile> games = {});
    ~Localization() override;

    // The catalog the pages read; its language changes under it.
    core::i18n::LiveCatalog &Text() { return text_; }
    // Each game's own words (its settings) in the language in use; follows a switch.
    const core::i18n::IGameTexts &GameTexts() const { return game_texts_; }
    // Another game library's texts (reloaded in place).
    void UseGameTexts(std::vector<core::i18n::GameTextFile> games) { game_texts_.Replace(std::move(games)); }
    // The code in use ("pt-BR").
    const std::string &Current() const { return current_; }
    // The fonts the scripts need, for the window's font atlas; the data stays alive as long as this object.
    std::vector<kit::FontFallback> Fonts();
    // Called after the language changed (the window bakes its fonts again, the pages' cached words go).
    std::function<void()> on_change;

    std::vector<ui::LanguageOption> Options() const override;
    std::string Chosen() const override { return chosen_; }
    std::string SystemName() const override;
    void Choose(const std::string &code) override;

  private:
    struct SystemFont; // a CJK or Thai font of the system, read once
    void Use(const std::string &code);
    std::shared_ptr<core::i18n::LangCatalog> Load(const std::string &code) const;
    std::string NameOf(const std::string &code) const;

    core::settings::ISettings &settings_;
    std::vector<std::string> codes_;
    std::shared_ptr<const core::i18n::ITextCatalog> english_;
    core::i18n::LiveCatalog text_;
    core::i18n::GameTextShelf game_texts_;
    std::shared_ptr<const core::i18n::LangCatalog> own_; // the language's own texts (null: English)
    std::string chosen_, system_, current_;
    std::vector<std::unique_ptr<SystemFont>> system_fonts_;
    std::vector<std::vector<ImWchar>> ranges_; // each fallback's glyphs, alive while the atlas is
};

} // namespace infinity::app
