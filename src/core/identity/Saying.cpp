#include "core/identity/Saying.h"

#include <algorithm>
#include <cstddef>

namespace infinity::core::identity {

std::string WordsOf(const i18n::ITextCatalog *texts, std::string_view kind, const Saying &said, std::string_view player) {
    constexpr std::ptrdiff_t kMost = 100; // letters, as the site takes them
    if (!texts || said.key.empty()) return {};
    const auto found = texts->Find(std::string(kind) + "." + said.key);
    if (!found) return {};
    const std::string_view text = *found;
    if (std::count_if(text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }) > kMost) return {};
    std::string out;
    for (size_t at = 0; at < text.size();) {
        const char c = text[at];
        if (static_cast<unsigned char>(c) < 0x20) return {};
        const size_t end = c == '{' ? text.find('}', at) : std::string_view::npos;
        if (end == std::string_view::npos) {
            out += c, ++at;
            continue;
        }
        const std::string name(text.substr(at + 1, end - at - 1));
        if (name == "player") out += player;
        else if (const auto it = said.params.find(name); it != said.params.end()) out += std::to_string(it->second);
        else return {};
        at = end + 1;
    }
    return out;
}

} // namespace infinity::core::identity