#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "core/i18n/TextCatalog.h"

namespace infinity::core::identity {

// What a game says of its player to their friends: which of its own texts, and the numbers in it. The words are the
// app's ("activity.raid", "notice.rescue" in the file its "texts" names), so a server can send none of its own.
struct Saying {
    std::string key; // "" nothing
    std::map<std::string, uint32_t> params;
    bool operator==(const Saying &) const = default;
};

// The text of kind ("activity", "notice") for it, with the player and the numbers put in. "" when there is none, or one that
// is not a single short line or asks for what was not sent: nothing is shown then. Pure.
std::string WordsOf(const i18n::ITextCatalog *texts, std::string_view kind, const Saying &said, std::string_view player);

} // namespace infinity::core::identity