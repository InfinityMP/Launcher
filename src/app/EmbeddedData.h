#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "core/games/GameCatalog.h"
#include "core/i18n/GameTexts.h"

namespace infinity::app {

// Data built into the executable, so the launcher is one file.
std::string_view EmbeddedEnglishText(); // data/i18n/en.lang
std::string_view EmbeddedChangelog();   // CHANGELOG.md

// Every language the launcher speaks: its code (as the file is named: "pt-BR", "zh-Hans") and its catalog.
struct EmbeddedLanguage {
    std::string_view code;
    std::string_view text;
};
std::vector<EmbeddedLanguage> EmbeddedLanguages(); // English first

// The games built into the launcher (data/games/<id>/).
std::vector<core::games::GameFiles> EmbeddedGames();
// Their own texts: every data/games/<id>/i18n/<language>.lang (en.lang the translators' source).
std::vector<core::i18n::GameTextFile> EmbeddedGameTexts();

// A game's art as PNG bytes: the Home tile (square), the game page's banner (hero), its logo, its box art (cover, 2:3,
// Add a game's card). Empty when it has none.
enum class GameArt { Square, Hero, Logo, Cover };
std::span<const unsigned char> EmbeddedArt(std::string_view game_id, GameArt kind);
// The Infinity logo as PNG bytes (data/brand/logo.png).
std::span<const unsigned char> EmbeddedBrandLogo();
// The programs' icons as PNG bytes (data/brand/icons/*.png, 256 x 256).
std::span<const unsigned char> EmbeddedLauncherIcon();
std::span<const unsigned char> EmbeddedUpdaterIcon();
// Infinity's backdrop as PNG bytes (data/brand/backdrop.png, 1672 x 540): the profile's band.
std::span<const unsigned char> EmbeddedBrandBackdrop();

} // namespace infinity::app
