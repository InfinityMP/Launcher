#include "app/EmbeddedData.h"

#include <span>
#include <string>

namespace infinity::app {

namespace {

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
constexpr char kEnglish[] = {
#embed "../../data/i18n/en.lang"
    , '\0'};

// The supported games: each recomp's recomplauncher.json and Infinity's infinity.json beside it.
constexpr char kMkwManifest[] = {
#embed "../../data/games/mkw/recomplauncher.json"
    , '\0'};
constexpr char kMkwInfinity[] = {
#embed "../../data/games/mkw/infinity.json"
    , '\0'};
constexpr char kStarFoxManifest[] = {
#embed "../../data/games/starfox/recomplauncher.json"
    , '\0'};
constexpr char kStarFoxInfinity[] = {
#embed "../../data/games/starfox/infinity.json"
    , '\0'};
constexpr char kMtfManifest[] = {
#embed "../../data/games/mtf/recomplauncher.json"
    , '\0'};
constexpr char kMtfInfinity[] = {
#embed "../../data/games/mtf/infinity.json"
    , '\0'};
// Each game's art (from the Infinity portal): the Home tile, the game page's banner, its logo.
constexpr unsigned char kMkwSquare[] = {
#embed "../../data/games/mkw/art/square.png"
};
constexpr unsigned char kMkwHero[] = {
#embed "../../data/games/mkw/art/hero.png"
};
constexpr unsigned char kMkwLogo[] = {
#embed "../../data/games/mkw/art/logo.png"
};
constexpr unsigned char kStarFoxSquare[] = {
#embed "../../data/games/starfox/art/square.png"
};
constexpr unsigned char kStarFoxHero[] = {
#embed "../../data/games/starfox/art/hero.png"
};
constexpr unsigned char kStarFoxLogo[] = {
#embed "../../data/games/starfox/art/logo.png"
};
constexpr unsigned char kMtfSquare[] = {
#embed "../../data/games/mtf/art/square.png"
};
constexpr unsigned char kMtfHero[] = {
#embed "../../data/games/mtf/art/hero.png"
};
constexpr unsigned char kMtfLogo[] = {
#embed "../../data/games/mtf/art/logo.png"
};
#pragma clang diagnostic pop

template <size_t N> constexpr std::span<const unsigned char> Bytes(const unsigned char (&data)[N]) { return {data, N}; }

template <size_t N> constexpr std::string_view View(const char (&text)[N]) { return {text, N - 1}; }

} // namespace

std::string_view EmbeddedEnglishText() { return View(kEnglish); }

std::vector<core::games::GameFiles> EmbeddedGames() {
    // the order Add a game lists them in
    return {
        {View(kMkwManifest), View(kMkwInfinity)},
        {View(kStarFoxManifest), View(kStarFoxInfinity)},
        {View(kMtfManifest), View(kMtfInfinity)},
    };
}

std::span<const unsigned char> EmbeddedArt(std::string_view game_id, GameArt kind) {
    struct Set {
        std::string_view id;
        std::span<const unsigned char> square, hero, logo;
    };
    static const Set kSets[] = {
        {"mkw", Bytes(kMkwSquare), Bytes(kMkwHero), Bytes(kMkwLogo)},
        {"starfox", Bytes(kStarFoxSquare), Bytes(kStarFoxHero), Bytes(kStarFoxLogo)},
        {"mtf", Bytes(kMtfSquare), Bytes(kMtfHero), Bytes(kMtfLogo)},
    };
    for (const Set &s : kSets) {
        if (s.id != game_id) continue;
        switch (kind) {
        case GameArt::Square: return s.square;
        case GameArt::Hero: return s.hero;
        case GameArt::Logo: return s.logo;
        }
    }
    return {};
}

} // namespace infinity::app
