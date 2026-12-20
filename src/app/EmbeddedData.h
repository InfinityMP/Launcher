#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "core/games/GamePacks.h"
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

// The game library built into the launcher (data/games): what it runs with until a newer one is downloaded.
const core::games::PackSet &EmbeddedPacks();
std::vector<core::games::GameFiles> EmbeddedGames();
std::vector<core::i18n::GameTextFile> EmbeddedGameTexts();
// The Infinity logo as PNG bytes (data/brand/logo.png).
std::span<const unsigned char> EmbeddedBrandLogo();
// The programs' icons as PNG bytes (data/brand/icons/*.png, 256 x 256).
std::span<const unsigned char> EmbeddedLauncherIcon();
std::span<const unsigned char> EmbeddedUpdaterIcon();
// Infinity's backdrop as PNG bytes (data/brand/backdrop.png, 1672 x 540): the profile's band.
std::span<const unsigned char> EmbeddedBrandBackdrop();

} // namespace infinity::app
