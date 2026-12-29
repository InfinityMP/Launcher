#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/i18n/TextCatalog.h"

namespace infinity::core::i18n {

// A game's own words (its settings' labels, helps, choices and categories, by the keys of core/games/SettingText.h) in
// the launcher's language. Pages ask it again each frame: a language switch shows at once.
class IGameTexts {
  public:
    virtual ~IGameTexts() = default;
    // The game's texts, by its id ("mkw"); null when it has none in the language (the manifest's English is shown).
    virtual std::shared_ptr<const ITextCatalog> For(std::string_view game_id) const = 0;
    // The same over the game's own English ("en" in its file), for what no manifest says: activity.* and notice.*
    // (core/identity/Saying.h). Null when it has neither.
    virtual std::shared_ptr<const ITextCatalog> OverEnglish(std::string_view game_id) const = 0;
};

// One file of data/games/<game>/i18n/<code>.lang.
struct GameTextFile {
    std::string_view game; // "mkw"
    std::string_view code; // "pt-BR", as data/i18n names the language
    std::string_view text;
};

// The games' files, in the language in use: its own file, then its kin's for what that lacks (pt and pt-BR, es and
// es-419: one language, written alike), then nothing (the manifest's English). English has none: en.lang is the
// translators' source, the manifest the text shown.
class GameTextShelf final : public IGameTexts {
  public:
    using Rewrite = std::function<std::string(const std::string &)>; // a script drawn otherwise than written
    explicit GameTextShelf(std::vector<GameTextFile> files) : files_(std::move(files)) {}

    // The language now in use, and how its texts are drawn (null: as written).
    void Use(std::string code, Rewrite rewrite);
    // Another game library's files, in the same language.
    void Replace(std::vector<GameTextFile> files) {
        files_ = std::move(files);
        loaded_.clear(), over_english_.clear();
    }
    std::shared_ptr<const ITextCatalog> For(std::string_view game_id) const override;
    std::shared_ptr<const ITextCatalog> OverEnglish(std::string_view game_id) const override;
    // Calls fn(text) for every text of the language in use, as drawn (the glyphs its font needs).
    void ForEachText(const std::function<void(const std::string &)> &fn) const;

  private:
    std::shared_ptr<LangCatalog> Load(std::string_view game, std::string_view code) const;

    std::vector<GameTextFile> files_;
    std::string code_ = "en";
    Rewrite rewrite_;
    mutable std::map<std::string, std::shared_ptr<const ITextCatalog>, std::less<>> loaded_, over_english_; // by game, this language's
};

// The language whose file a language uses for what its own lacks ("pt" -> "pt-BR", "es-419" -> "es"), among codes; ""
// when none. Chinese has none: its two scripts differ.
std::string KinLanguage(std::string_view code, const std::vector<std::string_view> &codes);

} // namespace infinity::core::i18n
