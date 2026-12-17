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

// "1.2 GB", "340 MB"
inline std::string BytesText(uint64_t bytes) {
    const double gb = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    if (gb >= 1) return std::format("{:.1f} GB", gb);
    return std::format("{} MB", bytes / (1024 * 1024));
}

} // namespace infinity::ui
