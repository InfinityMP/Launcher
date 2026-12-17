#include "app/Localization.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>

#include "app/EmbeddedData.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/games/JsonRead.h"

namespace infinity::app {

namespace fs = std::filesystem;
namespace json = core::games::json;
using core::i18n::LangCatalog;

namespace {

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
// Noto Sans Arabic Medium (SIL OFL 1.1, ui/fonts/LICENSE-NotoSansArabic.txt) cut to the joined letters (Presentation
// Forms-B) and Arabic punctuation, as mkw-recomp ships it (tools/i18n/arabic_font.py).
constexpr unsigned char kArabicFont[] = {
#embed "../ui/fonts/NotoSansArabic-Medium.ttf"
};
// Hindi's syllables, one glyph each at the private-use code points of data/i18n/hi.syllables.tsv, drawn from Noto Sans
// Devanagari Medium (SIL OFL 1.1) by tools/i18n/devanagari_font.py.
constexpr unsigned char kDevanagariFont[] = {
#embed "../ui/fonts/NotoSansDevanagari-Syllables-Medium.ttf"
};
#pragma clang diagnostic pop

constexpr ImWchar kArabicRanges[] = {0x060C, 0x060C, 0x061B, 0x061B, 0x061F, 0x061F, 0x0640, 0x0640, 0x066A, 0x066A, 0xFE70, 0xFEFC, 0};
constexpr ImWchar kDevanagariRanges[] = {0xF100, 0xF7FF, 0};

// The languages ImGui needs a system font for, and where the system keeps one (as mkw-recomp's plat_font_path).
struct SystemFontPlace {
    const char *code;
    std::vector<const char *> windows, unix_files;
};
const SystemFontPlace kSystemFonts[] = {
    {"ja", {"YuGothM.ttc", "meiryo.ttc", "msgothic.ttc"}, {}},
    {"ko", {"malgun.ttf", "gulim.ttc"}, {}},
    {"zh-Hans", {"msyh.ttc", "simsun.ttc"}, {}},
    {"zh-Hant", {"msjh.ttc", "mingliu.ttc"}, {}},
    {"th", {"LeelawUI.ttf", "tahoma.ttf"},
     {"/usr/share/fonts/noto/NotoSansThai-Regular.ttf", "/usr/share/fonts/truetype/noto/NotoSansThai-Regular.ttf",
      "/usr/share/fonts/google-noto/NotoSansThai-Regular.ttf", "/usr/share/fonts/opentype/noto/NotoSansThai-Regular.otf",
      "/usr/share/fonts/noto/NotoSansThai[wdth,wght].ttf"}},
};
#if !defined(_WIN32)
const char *const kLinuxCjk[] = {
    "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",       "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
};
#endif

fs::path FindSystemFont(const SystemFontPlace &place) {
    std::error_code ec;
#if defined(_WIN32)
    const fs::path fonts = core::platform::EnvPath("WINDIR") / "Fonts";
    for (const char *file : place.windows)
        if (fs::is_regular_file(fonts / file, ec)) return fonts / file;
#else
    for (const char *file : place.unix_files)
        if (fs::is_regular_file(file, ec)) return file;
    if (std::string_view(place.code) != "th")
        for (const char *file : kLinuxCjk)
            if (fs::is_regular_file(file, ec)) return file;
#endif
    return {};
}

std::string ReadFile(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

// What the computer's settings ask for, in their order ("pt-BR", "en-US").
std::vector<std::string> PreferredLocales() {
    std::vector<std::string> out;
    int count = 0;
    if (SDL_Locale **locales = SDL_GetPreferredLocales(&count)) {
        for (int i = 0; i < count; ++i) {
            if (!locales[i] || !locales[i]->language) continue;
            std::string l = locales[i]->language;
            if (locales[i]->country) l += std::string("-") + locales[i]->country;
            out.push_back(std::move(l));
        }
        SDL_free(locales);
    }
    return out;
}

void AddText(ImFontGlyphRangesBuilder &b, std::string_view text) { b.AddText(text.data(), text.data() + text.size()); }

} // namespace

struct Localization::SystemFont {
    std::string code;
    std::string data; // the file, alive while the atlas uses it
};

Localization::Localization(fs::path settings)
    : settings_(std::move(settings)), text_(std::make_shared<LangCatalog>(LangCatalog::Parse(EmbeddedEnglishText()))) {
    english_ = std::make_shared<LangCatalog>(LangCatalog::Parse(EmbeddedEnglishText()));
    syllables_ = core::i18n::SyllableTable::Parse(EmbeddedHindiSyllables());
    for (const EmbeddedLanguage &l : EmbeddedLanguages()) codes_.emplace_back(l.code);
    system_ = core::i18n::MatchLocale(PreferredLocales(), codes_);
    if (const std::string text = ReadFile(settings_); !text.empty()) {
        const json::Doc doc(text);
        chosen_ = json::Str(doc.Root(), "language");
    }
    if (std::find(codes_.begin(), codes_.end(), chosen_) == codes_.end()) chosen_.clear();
    std::string use = chosen_.empty() ? system_ : chosen_;
    if (const char *forced = SDL_getenv("INFINITY_LANG"); forced && *forced) use = core::i18n::MatchLocale({forced}, codes_);
    Use(use);
}

Localization::~Localization() = default;

std::shared_ptr<LangCatalog> Localization::Load(const std::string &code) const {
    for (const EmbeddedLanguage &l : EmbeddedLanguages()) {
        if (l.code != code) continue;
        auto catalog = std::make_shared<LangCatalog>(LangCatalog::Parse(l.text));
        if (code == "ar") catalog->Rewrite([](const std::string &v) { return core::i18n::ShapeArabic(v); });
        if (code == "hi") catalog->Rewrite([&](const std::string &v) { return syllables_.Encode(v); });
        return catalog;
    }
    return nullptr;
}

void Localization::Use(const std::string &code) {
    current_ = code;
    auto catalog = code == "en" ? nullptr : Load(code);
    own_ = catalog;
    if (catalog) text_.Set(std::make_shared<core::i18n::FallbackCatalog>(catalog, english_));
    else current_ = "en", text_.Set(english_);
    core::log::Info("language: {}{}", current_, chosen_.empty() ? " (the computer's)" : "");
}

std::string Localization::NameOf(const std::string &code) const {
    for (const EmbeddedLanguage &l : EmbeddedLanguages()) {
        if (l.code != code) continue;
        const LangCatalog catalog = LangCatalog::Parse(l.text);
        const std::string name(catalog.Find("language.name").value_or(code));
        if (code == "ar") return core::i18n::ShapeArabic(name);
        if (code == "hi") return syllables_.Encode(name);
        return name;
    }
    return code;
}

std::vector<ui::LanguageOption> Localization::Options() const {
    std::vector<ui::LanguageOption> out;
    for (const std::string &code : codes_) out.push_back({code, NameOf(code)});
    return out;
}

std::string Localization::SystemName() const { return NameOf(system_); }

void Localization::Choose(const std::string &code) {
    chosen_ = std::find(codes_.begin(), codes_.end(), code) != codes_.end() ? code : "";
    Save();
    Use(chosen_.empty() ? system_ : chosen_);
    if (on_change) on_change();
}

void Localization::Save() const {
    std::error_code ec;
    fs::create_directories(settings_.parent_path(), ec);
    std::ofstream out(settings_, std::ios::binary | std::ios::trunc);
    out << "{\n  \"language\": \"" << chosen_ << "\"\n}\n";
    if (!out) core::log::Warning("language: {} could not be written", core::platform::ToUtf8(settings_));
}

std::vector<kit::FontFallback> Localization::Fonts() {
    std::vector<kit::FontFallback> out;
    // Arabic and Hindi always: the language list names each language in its own script. Noto's em holds tall
    // ascenders and deep tails, so beside Nunito they are drawn larger and lowered by what that adds (mkw-recomp's
    // menu_look.cpp numbers).
    kit::FontFallback arabic;
    arabic.font = {kArabicFont, sizeof kArabicFont};
    arabic.ranges = kArabicRanges;
    arabic.size_scale = 1.3f;
    arabic.offset_y = 0.12f;
    out.push_back(arabic);
    kit::FontFallback devanagari;
    devanagari.font = {kDevanagariFont, sizeof kDevanagariFont};
    devanagari.ranges = kDevanagariRanges;
    devanagari.size_scale = 1.15f;
    out.push_back(devanagari);

    // CJK and Thai from the system: each its language's name, and every text of the language in use
    ranges_.clear();
    ranges_.reserve(std::size(kSystemFonts));
    for (const SystemFontPlace &place : kSystemFonts) {
        SystemFont *font = nullptr;
        for (const auto &f : system_fonts_)
            if (f->code == place.code) font = f.get();
        if (!font) {
            auto loaded = std::make_unique<SystemFont>();
            loaded->code = place.code;
            if (const fs::path file = FindSystemFont(place); !file.empty()) loaded->data = ReadFile(file);
            if (loaded->data.empty()) core::log::Info("language: no system font for {}", place.code);
            font = system_fonts_.emplace_back(std::move(loaded)).get();
        }
        if (font->data.size() < 1024) continue;
        ImFontGlyphRangesBuilder b;
        AddText(b, NameOf(place.code));
        if (current_ == place.code && own_)
            own_->ForEach([&](const std::string &, const std::string &v) { AddText(b, v); });
        ImVector<ImWchar> built;
        b.BuildRanges(&built);
        auto &r = ranges_.emplace_back(built.begin(), built.end());
        kit::FontFallback fb;
        fb.font = {font->data.data(), font->data.size()};
        fb.ranges = r.data();
        out.push_back(fb);
    }
    return out;
}

} // namespace infinity::app
