#include "app/EmbeddedData.h"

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
#pragma clang diagnostic pop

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

} // namespace infinity::app
