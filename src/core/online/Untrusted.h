#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace infinity::core::online {

// What strangers and servers say, made safe to show and to hand to a game. All pure.

// A text to show: no control characters nor spaces around it, cut at a whole UTF-8 character.
std::string CleanText(std::string text, size_t most);
// A text as one part of an address: "Cy D" is "Cy%20D".
std::string UrlPart(std::string_view text);

// Where a game on the Infinity SDK is told to go (INFINITY_PLAY): a room's id or code, or a server's address.
bool IsPlace(std::string_view place);
// The place behind the address a friend plays at, as the Identity Provider passes it on: a room has one made of its code
// ("https://k7q2-m9xd.code.infinity.invalid" -> "K7Q2-M9XD"), a server its own. "" where nobody can follow.
std::string PlaceAt(std::string_view address);

} // namespace infinity::core::online