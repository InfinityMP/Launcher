#pragma once

#include <algorithm>
#include <string_view>

namespace infinity::core::games {

// What the network's lists may call things: nothing else gets into an address, a path or what a seal signs.

// Letters, digits and `more`, at most `most` of them, and at least one.
inline bool Plain(std::string_view text, std::string_view more, size_t most) {
    return !text.empty() && text.size() <= most && std::all_of(text.begin(), text.end(), [&](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || more.find(c) != std::string_view::npos;
    });
}

inline bool IsHash(std::string_view text) {
    return text.size() == 64 && std::all_of(text.begin(), text.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// An app's id on the network: 3 to 24 of a-z 0-9.
inline bool IsApp(std::string_view text) {
    return text.size() >= 3 && Plain(text, "", 24) && std::none_of(text.begin(), text.end(), [](char c) { return c >= 'A' && c <= 'Z'; });
}

inline bool IsRepo(std::string_view text) {
    const size_t slash = text.find('/');
    return slash != std::string_view::npos && Plain(text.substr(0, slash), "-", 64) && Plain(text.substr(slash + 1), "-._", 100) &&
           text[slash + 1] != '.';
}

} // namespace infinity::core::games