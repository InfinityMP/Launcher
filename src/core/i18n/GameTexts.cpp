#include "core/i18n/GameTexts.h"

namespace infinity::core::i18n {

namespace {

std::string_view Primary(std::string_view code) { return code.substr(0, code.find('-')); }

} // namespace

std::string KinLanguage(std::string_view code, const std::vector<std::string_view> &codes) {
    const std::string_view primary = Primary(code);
    if (primary == "zh" || primary == "en") return {};
    for (const std::string_view other : codes)
        if (other != code && Primary(other) == primary) return std::string(other);
    return {};
}

void GameTextShelf::Use(std::string code, Rewrite rewrite) {
    code_ = std::move(code);
    rewrite_ = std::move(rewrite);
    loaded_.clear(), over_english_.clear();
}

std::shared_ptr<LangCatalog> GameTextShelf::Load(std::string_view game, std::string_view code) const {
    for (const GameTextFile &f : files_) {
        if (f.game != game || f.code != code) continue;
        auto catalog = std::make_shared<LangCatalog>(LangCatalog::Parse(f.text));
        if (rewrite_) catalog->Rewrite(rewrite_);
        return catalog;
    }
    return nullptr;
}

std::shared_ptr<const ITextCatalog> GameTextShelf::For(std::string_view game_id) const {
    if (const auto it = loaded_.find(game_id); it != loaded_.end()) return it->second;
    std::shared_ptr<const ITextCatalog> out;
    if (code_ != "en") {
        std::vector<std::string_view> codes;
        for (const GameTextFile &f : files_)
            if (f.game == game_id) codes.push_back(f.code);
        std::shared_ptr<const ITextCatalog> own = Load(game_id, code_), kin;
        if (const std::string k = KinLanguage(code_, codes); !k.empty()) kin = Load(game_id, k);
        if (own && kin) out = std::make_shared<FallbackCatalog>(own, kin);
        else out = own ? own : kin;
    }
    loaded_.emplace(std::string(game_id), out);
    return out;
}

std::shared_ptr<const ITextCatalog> GameTextShelf::OverEnglish(std::string_view game_id) const {
    if (const auto it = over_english_.find(game_id); it != over_english_.end()) return it->second;
    const std::shared_ptr<const ITextCatalog> own = For(game_id), english = Load(game_id, "en");
    std::shared_ptr<const ITextCatalog> out = own && english ? std::make_shared<FallbackCatalog>(own, english) : own ? own : english;
    over_english_.emplace(std::string(game_id), out);
    return out;
}

void GameTextShelf::ForEachText(const std::function<void(const std::string &)> &fn) const {
    if (code_ == "en") return;
    for (const GameTextFile &f : files_) // its own files (a kin's is of the same script)
        if (f.code == code_) Load(f.game, f.code)->ForEach([&](const std::string &, const std::string &value) { fn(value); });
}

} // namespace infinity::core::i18n
