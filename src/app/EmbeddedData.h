#pragma once

#include <span>
#include <string_view>
#include <vector>

#include "core/games/GameCatalog.h"

namespace infinity::app {

// Data built into the executable, so the launcher is one file.
std::string_view EmbeddedEnglishText(); // data/i18n/en.lang

// The games built into the launcher (data/games/<id>/).
std::vector<core::games::GameFiles> EmbeddedGames();

// A game's art as PNG bytes: the Home tile (square), the game page's banner (hero), its logo. Empty when it has none.
enum class GameArt { Square, Hero, Logo };
std::span<const unsigned char> EmbeddedArt(std::string_view game_id, GameArt kind);

} // namespace infinity::app
