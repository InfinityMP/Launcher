#pragma once

#include <string_view>
#include <vector>

#include "core/games/GameCatalog.h"

namespace infinity::app {

// Data built into the executable, so the launcher is one file.
std::string_view EmbeddedEnglishText(); // data/i18n/en.lang

// The games built into the launcher (data/games/<id>/).
std::vector<core::games::GameFiles> EmbeddedGames();

} // namespace infinity::app
