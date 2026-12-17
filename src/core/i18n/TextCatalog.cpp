#include "core/i18n/TextCatalog.h"

namespace infinity::core::i18n {

namespace {

std::string_view Trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    const auto last = s.find_last_not_of(" \t\r");
    return s.substr(first, last - first + 1);
}

std::string Unescape(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            const char next = value[i + 1];
            if (next == 'n') { out += '\n'; ++i; continue; }
            if (next == '\\') { out += '\\'; ++i; continue; }
        }
        out += value[i];
    }
    return out;
}

} // namespace

std::string_view ITextCatalog::Get(std::string_view key) const { return Find(key).value_or(key); }

LangCatalog LangCatalog::Parse(std::string_view text) {
    LangCatalog catalog;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3); // a BOM some editors add
    while (!text.empty()) {
        const auto end = text.find('\n');
        const auto line = Trim(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        if (line.empty() || line.front() == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const auto key = Trim(line.substr(0, eq));
        if (key.empty()) continue;
        catalog.texts_.insert_or_assign(std::string(key), Unescape(Trim(line.substr(eq + 1))));
    }
    return catalog;
}

std::optional<std::string_view> LangCatalog::Find(std::string_view key) const {
    const auto it = texts_.find(key);
    if (it == texts_.end()) return std::nullopt;
    return std::string_view(it->second);
}

FallbackCatalog::FallbackCatalog(std::shared_ptr<const ITextCatalog> primary, std::shared_ptr<const ITextCatalog> fallback)
    : primary_(std::move(primary)), fallback_(std::move(fallback)) {}

std::optional<std::string_view> FallbackCatalog::Find(std::string_view key) const {
    if (primary_) {
        if (auto text = primary_->Find(key)) return text;
    }
    return fallback_ ? fallback_->Find(key) : std::nullopt;
}

} // namespace infinity::core::i18n
