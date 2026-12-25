#include "OurGames.h"

#include <cstdint>
#include <string_view>

namespace infinity::app {

namespace {

struct GameFileBytes {
    const char *game, *name; // "mkw", its file: "infinity.json", "art/cover.png", "i18n/pt-BR.lang"
    std::string_view bytes;
};
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions" // #embed
#include "EmbeddedGames.inc"
#pragma clang diagnostic pop

} // namespace

const core::games::PackSet &EmbeddedPacks() {
    static const core::games::PackSet packs = [] {
        std::vector<core::games::GamePack> games;
        for (const GameFileBytes &f : kGameFiles) { // a game's files follow each other, in library.json's order
            if (games.empty() || games.back().id != f.game) games.emplace_back().id = f.game;
            core::games::GamePack &g = games.back();
            const std::string_view name = f.name, kind = name.substr(name.find('/') + 1), stem = kind.substr(0, kind.rfind('.'));
            if (name == "recomplauncher.json") g.files.recomplauncher_json = f.bytes;
            else if (name == "infinity.json") g.files.infinity_json = f.bytes;
            else if (name.starts_with("art/")) g.art.emplace(stem, f.bytes);
            else if (name.starts_with("i18n/")) g.texts.emplace(stem, f.bytes);
        }
        return core::games::PackSet(kGameLibraryRevision, std::move(games));
    }();
    return packs;
}

std::vector<core::games::GameFiles> EmbeddedGames() { return EmbeddedPacks().Files(); }

std::vector<core::i18n::GameTextFile> EmbeddedGameTexts() { return EmbeddedPacks().Texts(); }

} // namespace infinity::app
