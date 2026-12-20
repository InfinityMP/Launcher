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

// The games (data/games/library.json and each game's folder), whichever there are: src/CMakeLists.txt lists them.
struct GameFileBytes {
    const char *game, *name; // "mkw", its file: "infinity.json", "art/cover.png", "i18n/pt-BR.lang"
    std::string_view bytes;
};
#include "EmbeddedGames.inc"// The Infinity logo (the portal's), on a transparent ground.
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
std::span<const unsigned char> EmbeddedBrandLogo() { return Bytes(kBrandLogo); }

std::span<const unsigned char> EmbeddedLauncherIcon() { return Bytes(kLauncherIcon); }

std::span<const unsigned char> EmbeddedUpdaterIcon() { return Bytes(kUpdaterIcon); }

std::span<const unsigned char> EmbeddedBrandBackdrop() { return Bytes(kBrandBackdrop); }

} // namespace infinity::app
