#include "app/EmbeddedData.h"

#include <span>
#include <string>

namespace infinity::app {

namespace {

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
// the launcher's history, shown under the bell on Home (CHANGELOG.md)
constexpr char kChangelog[] = {
#embed "../../CHANGELOG.md"
    , '\0'};
constexpr char kEnglish[] = {
#embed "../../data/i18n/en.lang"
    , '\0'};
// Every other language (data/i18n/<code>.lang), English filling what one lacks.
constexpr char kLang_ar[] = {
#embed "../../data/i18n/ar.lang"
    , '\0'};
constexpr char kLang_ca[] = {
#embed "../../data/i18n/ca.lang"
    , '\0'};
constexpr char kLang_de[] = {
#embed "../../data/i18n/de.lang"
    , '\0'};
constexpr char kLang_es_419[] = {
#embed "../../data/i18n/es-419.lang"
    , '\0'};
constexpr char kLang_es[] = {
#embed "../../data/i18n/es.lang"
    , '\0'};
constexpr char kLang_eu[] = {
#embed "../../data/i18n/eu.lang"
    , '\0'};
constexpr char kLang_fr[] = {
#embed "../../data/i18n/fr.lang"
    , '\0'};
constexpr char kLang_gl[] = {
#embed "../../data/i18n/gl.lang"
    , '\0'};
constexpr char kLang_id[] = {
#embed "../../data/i18n/id.lang"
    , '\0'};
constexpr char kLang_it[] = {
#embed "../../data/i18n/it.lang"
    , '\0'};
constexpr char kLang_ja[] = {
#embed "../../data/i18n/ja.lang"
    , '\0'};
constexpr char kLang_ko[] = {
#embed "../../data/i18n/ko.lang"
    , '\0'};
constexpr char kLang_nl[] = {
#embed "../../data/i18n/nl.lang"
    , '\0'};
constexpr char kLang_pl[] = {
#embed "../../data/i18n/pl.lang"
    , '\0'};
constexpr char kLang_pt_BR[] = {
#embed "../../data/i18n/pt-BR.lang"
    , '\0'};
constexpr char kLang_pt[] = {
#embed "../../data/i18n/pt.lang"
    , '\0'};
constexpr char kLang_ru[] = {
#embed "../../data/i18n/ru.lang"
    , '\0'};
constexpr char kLang_th[] = {
#embed "../../data/i18n/th.lang"
    , '\0'};
constexpr char kLang_tr[] = {
#embed "../../data/i18n/tr.lang"
    , '\0'};
constexpr char kLang_uk[] = {
#embed "../../data/i18n/uk.lang"
    , '\0'};
constexpr char kLang_vi[] = {
#embed "../../data/i18n/vi.lang"
    , '\0'};
constexpr char kLang_zh_Hans[] = {
#embed "../../data/i18n/zh-Hans.lang"
    , '\0'};
constexpr char kLang_zh_Hant[] = {
#embed "../../data/i18n/zh-Hant.lang"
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
constexpr char kMk8Manifest[] = {
#embed "../../data/games/mk8/recomplauncher.json"
    , '\0'};
constexpr char kMk8Infinity[] = {
#embed "../../data/games/mk8/infinity.json"
    , '\0'};
constexpr char kDreadManifest[] = {
#embed "../../data/games/dread/recomplauncher.json"
    , '\0'};
constexpr char kDreadInfinity[] = {
#embed "../../data/games/dread/infinity.json"
    , '\0'};
constexpr char kGoldenEyeManifest[] = {
#embed "../../data/games/goldeneye/recomplauncher.json"
    , '\0'};
constexpr char kGoldenEyeInfinity[] = {
#embed "../../data/games/goldeneye/infinity.json"
    , '\0'};
constexpr char kOverbrightManifest[] = {
#embed "../../data/games/overbright/recomplauncher.json"
    , '\0'};
constexpr char kOverbrightInfinity[] = {
#embed "../../data/games/overbright/infinity.json"
    , '\0'};
// Each game's own texts (data/games/<id>/i18n/<language>.lang), whichever there are: src/CMakeLists.txt lists them.
struct GameTextBytes {
    const char *game, *code, *text;
    size_t size;
};
#include "EmbeddedGameTexts.inc"
// The Infinity logo (the portal's), on a transparent ground.
constexpr unsigned char kBrandLogo[] = {
#embed "../../data/brand/logo.png"
};
// The programs' icons (tools/brand/make_icons.py).
constexpr unsigned char kLauncherIcon[] = {
#embed "../../data/brand/icons/launcher.png"
};
constexpr unsigned char kUpdaterIcon[] = {
#embed "../../data/brand/icons/updater.png"
};
// Infinity's backdrop: its neon network around the mark, cut to a wide strip.
constexpr unsigned char kBrandBackdrop[] = {
#embed "../../data/brand/backdrop.png"
};

// Each game's art (from the Infinity portal): the Home tile, the game page's banner, its logo, its box art.
constexpr unsigned char kMkwSquare[] = {
#embed "../../data/games/mkw/art/square.png"
};
constexpr unsigned char kMkwHero[] = {
#embed "../../data/games/mkw/art/hero.png"
};
constexpr unsigned char kMkwLogo[] = {
#embed "../../data/games/mkw/art/logo.png"
};
constexpr unsigned char kMkwCover[] = {
#embed "../../data/games/mkw/art/cover.png"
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
constexpr unsigned char kStarFoxCover[] = {
#embed "../../data/games/starfox/art/cover.png"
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
constexpr unsigned char kMtfCover[] = {
#embed "../../data/games/mtf/art/cover.png"
};
constexpr unsigned char kMk8Square[] = {
#embed "../../data/games/mk8/art/square.png"
};
constexpr unsigned char kMk8Hero[] = {
#embed "../../data/games/mk8/art/hero.png"
};
constexpr unsigned char kMk8Logo[] = {
#embed "../../data/games/mk8/art/logo.png"
};
constexpr unsigned char kMk8Cover[] = {
#embed "../../data/games/mk8/art/cover.png"
};
constexpr unsigned char kDreadSquare[] = {
#embed "../../data/games/dread/art/square.png"
};
constexpr unsigned char kDreadHero[] = {
#embed "../../data/games/dread/art/hero.png"
};
constexpr unsigned char kDreadLogo[] = {
#embed "../../data/games/dread/art/logo.png"
};
constexpr unsigned char kDreadCover[] = {
#embed "../../data/games/dread/art/cover.png"
};
constexpr unsigned char kOverbrightSquare[] = {
#embed "../../data/games/overbright/art/square.png"
};
constexpr unsigned char kOverbrightHero[] = {
#embed "../../data/games/overbright/art/hero.png"
};
constexpr unsigned char kOverbrightLogo[] = {
#embed "../../data/games/overbright/art/logo.png"
};
constexpr unsigned char kOverbrightCover[] = {
#embed "../../data/games/overbright/art/cover.png"
};
constexpr unsigned char kGoldenEyeSquare[] = {
#embed "../../data/games/goldeneye/art/square.png"
};
constexpr unsigned char kGoldenEyeHero[] = {
#embed "../../data/games/goldeneye/art/hero.png"
};
constexpr unsigned char kGoldenEyeLogo[] = {
#embed "../../data/games/goldeneye/art/logo.png"
};
constexpr unsigned char kGoldenEyeCover[] = {
#embed "../../data/games/goldeneye/art/cover.png"
};
#pragma clang diagnostic pop

template <size_t N> constexpr std::span<const unsigned char> Bytes(const unsigned char (&data)[N]) { return {data, N}; }

template <size_t N> constexpr std::string_view View(const char (&text)[N]) { return {text, N - 1}; }

} // namespace

std::string_view EmbeddedEnglishText() { return View(kEnglish); }
std::string_view EmbeddedChangelog() { return View(kChangelog); }

std::vector<EmbeddedLanguage> EmbeddedLanguages() {
    return {
        {"en", View(kEnglish)},
        {"ar", View(kLang_ar)},
        {"ca", View(kLang_ca)},
        {"de", View(kLang_de)},
        {"es-419", View(kLang_es_419)},
        {"es", View(kLang_es)},
        {"eu", View(kLang_eu)},
        {"fr", View(kLang_fr)},
        {"gl", View(kLang_gl)},
        {"id", View(kLang_id)},
        {"it", View(kLang_it)},
        {"ja", View(kLang_ja)},
        {"ko", View(kLang_ko)},
        {"nl", View(kLang_nl)},
        {"pl", View(kLang_pl)},
        {"pt-BR", View(kLang_pt_BR)},
        {"pt", View(kLang_pt)},
        {"ru", View(kLang_ru)},
        {"th", View(kLang_th)},
        {"tr", View(kLang_tr)},
        {"uk", View(kLang_uk)},
        {"vi", View(kLang_vi)},
        {"zh-Hans", View(kLang_zh_Hans)},
        {"zh-Hant", View(kLang_zh_Hant)},
    };
}

std::vector<core::games::GameFiles> EmbeddedGames() {
    // the order Add a game lists them in
    return {
        {View(kMkwManifest), View(kMkwInfinity)},
        {View(kStarFoxManifest), View(kStarFoxInfinity)},
        {View(kMtfManifest), View(kMtfInfinity)},
        {View(kMk8Manifest), View(kMk8Infinity)},
        {View(kDreadManifest), View(kDreadInfinity)},
        {View(kGoldenEyeManifest), View(kGoldenEyeInfinity)},
        {View(kOverbrightManifest), View(kOverbrightInfinity)},
    };
}

std::vector<core::i18n::GameTextFile> EmbeddedGameTexts() {
    std::vector<core::i18n::GameTextFile> out;
    for (const GameTextBytes &f : kGameTexts)
        if (f.text) out.push_back({f.game, f.code, {f.text, f.size}});
    return out;
}

std::span<const unsigned char> EmbeddedBrandLogo() { return Bytes(kBrandLogo); }

std::span<const unsigned char> EmbeddedLauncherIcon() { return Bytes(kLauncherIcon); }

std::span<const unsigned char> EmbeddedUpdaterIcon() { return Bytes(kUpdaterIcon); }

std::span<const unsigned char> EmbeddedBrandBackdrop() { return Bytes(kBrandBackdrop); }

std::span<const unsigned char> EmbeddedArt(std::string_view game_id, GameArt kind) {
    struct Set {
        std::string_view id;
        std::span<const unsigned char> square, hero, logo, cover;
    };
    static const Set kSets[] = {
        {"mkw", Bytes(kMkwSquare), Bytes(kMkwHero), Bytes(kMkwLogo), Bytes(kMkwCover)},
        {"starfox", Bytes(kStarFoxSquare), Bytes(kStarFoxHero), Bytes(kStarFoxLogo), Bytes(kStarFoxCover)},
        {"mtf", Bytes(kMtfSquare), Bytes(kMtfHero), Bytes(kMtfLogo), Bytes(kMtfCover)},
        {"mk8", Bytes(kMk8Square), Bytes(kMk8Hero), Bytes(kMk8Logo), Bytes(kMk8Cover)},
        {"dread", Bytes(kDreadSquare), Bytes(kDreadHero), Bytes(kDreadLogo), Bytes(kDreadCover)},
        {"goldeneye", Bytes(kGoldenEyeSquare), Bytes(kGoldenEyeHero), Bytes(kGoldenEyeLogo), Bytes(kGoldenEyeCover)},
        {"overbright", Bytes(kOverbrightSquare), Bytes(kOverbrightHero), Bytes(kOverbrightLogo), Bytes(kOverbrightCover)},
    };
    for (const Set &s : kSets) {
        if (s.id != game_id) continue;
        switch (kind) {
        case GameArt::Square: return s.square;
        case GameArt::Hero: return s.hero;
        case GameArt::Logo: return s.logo;
        case GameArt::Cover: return s.cover;
        }
    }
    return {};
}

} // namespace infinity::app
