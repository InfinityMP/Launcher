#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/games/RecompManifest.h"
#include "core/i18n/TextCatalog.h"

namespace infinity::core::games {

// The keys of a manifest's words in a game's own texts (data/games/<id>/i18n/<language>.lang): by the ids of what they
// name, never by their English, so an English edit leaves every translation found. data/games/tools/game_texts.py writes the
// English file from the manifest with these keys.
namespace setting_keys {
std::string Label(const ManifestSetting &s);                    // "<setting id>"
std::string Help(const ManifestSetting &s);                     // "<setting id>.help"
std::string Choice(const ManifestSetting &s, std::size_t index); // "<setting id>.choice.<index>"
std::string Group(std::string_view group_id);                   // "group.<group id>"
inline constexpr std::string_view kAbout = "game.about";        // infinity.json's "about", the game's announcement
} // namespace setting_keys

// A choice's label has words to translate: a run of ASCII letters (2 or more, a lowercase one) that is not a name or a
// unit kept in every language ("Vulkan", "fps"). Not "Off" and "On" (the launcher's own settings.off and settings.on),
// nor a number, a size, an acronym ("60", "4x", "1080p", "SMAA"), nor a run touching anything not ASCII (an endonym:
// "日本語", "Español"). The rule of data/games/tools/game_texts.py, which keys only these.
bool ChoiceNeedsWords(std::string_view label);

// What a settings page shows of a manifest, in the player's language. Pages ask this, never the manifest's words.
class ISettingText {
  public:
    virtual ~ISettingText() = default;
    virtual std::string Label(const ManifestSetting &s) const = 0;
    virtual std::string Help(const ManifestSetting &s) const = 0; // "" when it has none
    virtual std::string Choice(const ManifestSetting &s, std::size_t index) const = 0;
    virtual std::string Group(const ManifestGroup &g) const = 0; // the settings without a group: "General"
};

// A manifest's words: the game's own text for the part (by its key), else the launcher's text when the manifest's word
// is one of its keys (Infinity's online options are written so), else the launcher's Off / On for a switch's choices,
// else the manifest's word as written (English).
class ManifestText final : public ISettingText {
  public:
    // game: the game's texts in the player's language (null: none); launcher: the launcher's catalog. Both outlive this.
    ManifestText(const i18n::ITextCatalog *game, const i18n::ITextCatalog &launcher) : game_(game), launcher_(launcher) {}

    std::string Label(const ManifestSetting &s) const override;
    std::string Help(const ManifestSetting &s) const override;
    std::string Choice(const ManifestSetting &s, std::size_t index) const override;
    std::string Group(const ManifestGroup &g) const override;

  private:
    std::string Word(const std::string &key, const std::string &word) const;

    const i18n::ITextCatalog *game_;
    const i18n::ITextCatalog &launcher_;
};

} // namespace infinity::core::games
