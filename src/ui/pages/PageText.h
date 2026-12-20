#pragma once

#include <cstdint>
#include <format>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

#include "core/i18n/TextCatalog.h"

namespace infinity::ui {

// A text of the catalog with its {tokens} filled in.
inline std::string Fill(const core::i18n::ITextCatalog &text, std::string_view key,
                        std::initializer_list<std::pair<std::string_view, std::string_view>> values = {}) {
    std::string out(text.Get(key));
    for (const auto &[token, value] : values) {
        const std::string t = "{" + std::string(token) + "}";
        for (size_t at = out.find(t); at != std::string::npos; at = out.find(t, at + value.size())) out.replace(at, t.size(), value);
    }
    return out;
}

// "Updated 12 min ago · every hour": the portal's boards, track records and players' stats, made from the game servers'
// hourly exports. at, now: Unix seconds (at 0: not told, "Updated every hour").
inline std::string UpdatedHourly(const core::i18n::ITextCatalog &text, int64_t at, int64_t now) {
    if (at <= 0) return Fill(text, "board.updated.unknown");
    const int64_t ago = now > at ? now - at : 0;
    const std::string when = ago < 60      ? Fill(text, "time.now")
                             : ago < 3600  ? Fill(text, "time.minutes", {{"count", std::to_string(ago / 60)}})
                             : ago < 86400 ? Fill(text, "time.hours", {{"count", std::to_string(ago / 3600)}})
                                           : Fill(text, "time.days", {{"count", std::to_string(ago / 86400)}});
    return Fill(text, "board.updated", {{"when", when}});
}

// "1.2 GB", "340 MB"
inline std::string BytesText(uint64_t bytes) {
    const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    if (gb >= 1) return std::format("{:.1f} GB", gb);
    return std::format("{} MB", bytes / (1024 * 1024));
}

} // namespace infinity::ui
