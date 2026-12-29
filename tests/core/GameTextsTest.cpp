#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <memory>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "OurGames.h"
#include "app/EmbeddedData.h"
#include "core/games/GameCatalog.h"
#include "core/games/SettingText.h"
#include "core/i18n/GameTexts.h"
#include "core/i18n/Scripts.h"
#include "core/i18n/TextCatalog.h"

using namespace infinity::core::games;
using namespace infinity::core::i18n;

namespace {

// What a game's en.lang must hold: every word of its settings page, by its key, in the manifest's English, and what its announcement says of it.
std::map<std::string, std::string> Words(const GameDescriptor &game) {
    const RecompManifest &m = game.manifest;
    std::map<std::string, std::string> out;
    if (!game.infinity.about.empty()) out[std::string(setting_keys::kAbout)] = game.infinity.about;
    std::vector<std::string> groups;
    for (const ManifestGroup &g : m.groups) groups.push_back(g.name);
    for (const ManifestSetting &s : m.settings)
        if (std::find(groups.begin(), groups.end(), s.group) == groups.end()) groups.push_back(s.group);
    for (const std::string &g : groups)
        if (!g.empty()) out[setting_keys::Group(g)] = g;
    for (const ManifestSetting &s : m.settings) {
        if (s.bind) out[setting_keys::Group(s.bind->section)] = s.bind->section;
        if (!s.label.empty()) out[setting_keys::Label(s)] = s.label;
        if (!s.help.empty()) out[setting_keys::Help(s)] = s.help;
        for (size_t i = 0; i < s.choices.size(); ++i)
            if (ChoiceNeedsWords(s.choices[i].label)) out[setting_keys::Choice(s, i)] = s.choices[i].label;
    }
    return out;
}

std::multiset<std::string> Placeholders(const std::string &text) {
    static const std::regex re(R"(\{[a-z_]+\}|%[sd])");
    std::multiset<std::string> out;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), re); it != std::sregex_iterator(); ++it) out.insert(it->str());
    return out;
}

const GameTextFile *FileOf(const std::vector<GameTextFile> &files, std::string_view game, std::string_view code) {
    for (const GameTextFile &f : files)
        if (f.game == game && f.code == code) return &f;
    return nullptr;
}

ManifestSetting Setting(std::string id, std::string label, std::string help, std::vector<std::string> choices) {
    ManifestSetting s;
    s.id = std::move(id), s.label = std::move(label), s.help = std::move(help);
    for (std::string &c : choices) s.choices.push_back({std::move(c), {}, {}});
    return s;
}

} // namespace

TEST_CASE("game texts: every game's en.lang is its manifest's settings words, by their keys") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    const auto files = infinity::app::EmbeddedGameTexts();
    REQUIRE(catalog.All().size() == 13);
    for (const GameDescriptor &g : catalog.All()) {
        INFO("game ", g.Id(), ": run data/games/tools/game_texts.py");
        const GameTextFile *en = FileOf(files, g.Id(), "en");
        REQUIRE(en);
        const LangCatalog english = LangCatalog::Parse(en->text);
        const std::map<std::string, std::string> words = Words(g);
        CHECK(words.empty() == (g.manifest.settings.empty() && g.infinity.about.empty())); // Underground 2's settings are all in the game
        for (const auto &[key, value] : words) { // every word the page shows has its key
            INFO("key ", key);
            const auto text = english.Find(key);
            REQUIRE(text);
            CHECK(std::string(*text) == value);
        }
        english.ForEach([&](const std::string &key, const std::string &) { // and every key names one
            INFO("key ", key);
            CHECK(words.contains(key));
        });
    }
}

TEST_CASE("game texts: every other language's file has only en.lang's keys, its placeholders kept") {
    const BuiltInCatalog catalog(infinity::app::EmbeddedGames());
    std::set<std::string> codes;
    for (const auto &l : infinity::app::EmbeddedLanguages()) codes.emplace(l.code);
    const auto files = infinity::app::EmbeddedGameTexts();
    for (const GameTextFile &f : files) {
        INFO("data/games/", std::string(f.game), "/i18n/", std::string(f.code), ".lang");
        CHECK(catalog.Find(f.game) != nullptr);
        CHECK(codes.contains(std::string(f.code)));
        CHECK_FALSE(f.text.starts_with("\xEF\xBB\xBF")); // UTF-8 without a BOM, as data/i18n
        if (f.code == "en") continue;
        const GameTextFile *en = FileOf(files, f.game, "en");
        REQUIRE(en);
        const LangCatalog english = LangCatalog::Parse(en->text), translated = LangCatalog::Parse(f.text);
        translated.ForEach([&](const std::string &key, const std::string &value) {
            INFO("key ", key);
            const auto source = english.Find(key);
            REQUIRE(source);
            CHECK_FALSE(value.empty());
            CHECK(Placeholders(value) == Placeholders(std::string(*source)));
        });
    }
}

TEST_CASE("game texts: a choice has words to translate unless it is a number, a name or Off / On") {
    for (const char *kept : {"Off", "On", "60", "4x", "1080p", "1x (1080p)", "1280 × 720", "SMAA", "AMD FSR 3.1", "Vulkan", "120 FPS",
                             "ZL", "日本語", "Español (España)", "21:9", "400 nits", "+"})
        CHECK_MESSAGE(!ChoiceNeedsWords(kept), kept);
    for (const char *words : {"Windowed", "None", "Automatic", "30 FPS (saves battery)", "Português (Brasil)", "Left stick click",
                              "Native Vulkan", "Quality (67%)"})
        CHECK_MESSAGE(ChoiceNeedsWords(words), words);
}

TEST_CASE("game texts: a setting's words come from the game's file, else the launcher's, else the manifest's") {
    const LangCatalog launcher = LangCatalog::Parse("settings.general = Geral\nsettings.off = Desativado\nsettings.on = Ativado\n"
                                                    "online.voice = Usar voz\n");
    const LangCatalog game = LangCatalog::Parse("vsync = Sincronia vertical\nvsync.choice.2 = Adaptativo\ngroup.Graphics = Gráficos\n");
    const ManifestText words(&game, launcher);
    const ManifestSetting vsync = Setting("vsync", "V-Sync", "Waits for the display.", {"Off", "On", "Adaptive", "Triple"});
    CHECK(words.Label(vsync) == "Sincronia vertical");
    CHECK(words.Help(vsync) == "Waits for the display."); // not translated yet: the manifest's English
    CHECK(words.Choice(vsync, 0) == "Desativado");          // Off and On: the launcher's
    CHECK(words.Choice(vsync, 1) == "Ativado");
    CHECK(words.Choice(vsync, 2) == "Adaptativo");
    CHECK(words.Choice(vsync, 3) == "Triple");
    CHECK(words.Group({"Graphics", "", false}) == "Gráficos");
    CHECK(words.Group({"Sound", "", false}) == "Sound");
    CHECK(words.Group({"", "", false}) == "Geral");
    CHECK(words.Help(Setting("x", "X", "", {})).empty());

    // no file for the game: the launcher's keys (Infinity's online options), else the manifest
    const ManifestText online(nullptr, launcher);
    CHECK(online.Label(Setting("voice", "online.voice", "", {})) == "Usar voz");
    CHECK(online.Label(vsync) == "V-Sync");
    CHECK(online.Choice(vsync, 1) == "Ativado");
    CHECK(online.Choice(vsync, 9).empty());
}

TEST_CASE("game texts: the language in use, then its kin, then the manifest; English is the manifest") {
    GameTextShelf shelf({{"mkw", "en", "vsync = V-Sync\nbloom = Bloom\n"},
                         {"mkw", "pt-BR", "vsync = Sincronia vertical\nbloom = Brilho\n"},
                         {"mkw", "pt", "vsync = Sincronização vertical\n"},
                         {"mkw", "ar", "bloom = \u0628\u064A\u062A\n"}});
    CHECK(shelf.For("mkw") == nullptr); // English: the manifest's own words
    REQUIRE(shelf.OverEnglish("mkw")); // what no manifest says is asked for so
    CHECK(shelf.OverEnglish("mkw")->Get("bloom") == "Bloom");
    CHECK(shelf.OverEnglish("starfox") == nullptr);

    shelf.Use("pt-BR", nullptr);
    REQUIRE(shelf.For("mkw"));
    CHECK(shelf.For("mkw")->Get("bloom") == "Brilho");
    CHECK(shelf.For("starfox") == nullptr);

    shelf.Use("pt", nullptr); // a switch shows at once; what pt lacks, pt-BR has
    CHECK(shelf.For("mkw")->Get("vsync") == "Sincronização vertical");
    CHECK(shelf.For("mkw")->Get("bloom") == "Brilho");

    shelf.Use("es", nullptr);
    CHECK(shelf.For("mkw") == nullptr);
    CHECK(shelf.OverEnglish("mkw")->Get("bloom") == "Bloom");

    shelf.Use("ar", [](const std::string &v) { return ShapeArabic(v); }); // drawn as the launcher's own Arabic
    CHECK(shelf.For("mkw")->Get("bloom") == "\uFE91\uFEF4\uFE96");
    CHECK(shelf.OverEnglish("mkw")->Get("bloom") == "\uFE91\uFEF4\uFE96"); // its own first
    CHECK(shelf.OverEnglish("mkw")->Get("vsync") == "V-Sync");
    int texts = 0;
    shelf.ForEachText([&](const std::string &) { ++texts; });
    CHECK(texts == 1);

    CHECK(KinLanguage("es-419", {"en", "es", "es-419"}) == "es");
    CHECK(KinLanguage("zh-Hant", {"zh-Hans", "zh-Hant"}).empty());
    CHECK(KinLanguage("de", {"en", "de"}).empty());
}
