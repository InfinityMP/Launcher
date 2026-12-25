#pragma once

#include <vector>

#include "core/games/GamePacks.h"
#include "core/i18n/GameTexts.h"

// InfinityMP's own games as their repository has them (data/games), for the tests. The launcher itself has none built in.
namespace infinity::app {

const core::games::PackSet &EmbeddedPacks();
std::vector<core::games::GameFiles> EmbeddedGames();
std::vector<core::i18n::GameTextFile> EmbeddedGameTexts();

} // namespace infinity::app
