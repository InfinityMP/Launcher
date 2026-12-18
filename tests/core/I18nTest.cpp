#include <doctest/doctest.h>

#include <regex>
#include <set>
#include <string>

#include "app/EmbeddedData.h"
#include "core/i18n/Languages.h"
#include "core/i18n/Scripts.h"
#include "core/i18n/TextCatalog.h"

using namespace infinity::core::i18n;

namespace {

const std::vector<std::string> kAvailable = {"en", "ar", "ca", "de", "es-419", "es", "pt-BR", "pt", "zh-Hans", "zh-Hant", "ja"};

// The {name} and %s / %d placeholders of a text, sorted (a translation may move them, never drop or add one).
std::multiset<std::string> Placeholders(const std::string &text) {
    static const std::regex re(R"(\{[a-z_]+\}|%[sd]|\\n)");
    std::multiset<std::string> out;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), re); it != std::sregex_iterator(); ++it) out.insert(it->str());
    return out;
}

} // namespace

TEST_CASE("i18n: the computer's locales choose a language, regions to their catalog") {
    CHECK(MatchLocale({"pt_BR.UTF-8"}, kAvailable) == "pt-BR");
    CHECK(MatchLocale({"pt-PT"}, kAvailable) == "pt");
    CHECK(MatchLocale({"es-MX"}, kAvailable) == "es-419");
    CHECK(MatchLocale({"es-ES"}, kAvailable) == "es");
    CHECK(MatchLocale({"es"}, kAvailable) == "es");
    CHECK(MatchLocale({"zh-TW"}, kAvailable) == "zh-Hant");
    CHECK(MatchLocale({"zh-Hant-HK"}, kAvailable) == "zh-Hant");
    CHECK(MatchLocale({"zh-CN"}, kAvailable) == "zh-Hans");
    CHECK(MatchLocale({"de-AT"}, kAvailable) == "de");
    CHECK(MatchLocale({"xx", "ja-JP"}, kAvailable) == "ja"); // the first one there is
    CHECK(MatchLocale({"xx"}, kAvailable) == "en");
    CHECK(MatchLocale({}, kAvailable) == "en");
}

TEST_CASE("i18n: Arabic is joined, lam-alef as one glyph, other text kept") {
    // بيت: beh initial, yeh medial, teh final
    CHECK(ShapeArabic("\u0628\u064A\u062A") == "\uFE91\uFEF4\uFE96");
    // لا: the lam-alef ligature, isolated
    CHECK(ShapeArabic("\u0644\u0627") == "\uFEFB");
    // a letter alone, and Latin beside it untouched
    CHECK(ShapeArabic("\u0628 150cc") == "\uFE8F 150cc");
    CHECK(ShapeArabic("Infinity") == "Infinity");
}

TEST_CASE("i18n: every language has every English text, with the same placeholders") {
    const auto languages = infinity::app::EmbeddedLanguages();
    REQUIRE(languages.size() == 24);
    const LangCatalog english = LangCatalog::Parse(infinity::app::EmbeddedEnglishText());
    for (const auto &l : languages) {
        const LangCatalog catalog = LangCatalog::Parse(l.text);
        INFO("language ", std::string(l.code));
        CHECK(catalog.Size() == english.Size());
        english.ForEach([&](const std::string &key, const std::string &value) {
            const auto translated = catalog.Find(key);
            INFO("key ", key);
            REQUIRE(translated);
            CHECK(Placeholders(std::string(*translated)) == Placeholders(value));
        });
    }
}

TEST_CASE("i18n: Arabic's vowel marks are left out, the letters around them still joined") {
    // بُ ت: beh with damma, then teh: beh initial, teh final
    CHECK(ShapeArabic("\u0628\u064F\u062A") == "\uFE91\uFE96");
}
