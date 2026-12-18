#pragma once

#include <string>
#include <string_view>

namespace infinity::core::i18n {

// ImGui draws one glyph per character, left to right, and shapes nothing. The scripts that join or reorder letters
// are written for it here, as mkw-recomp does (tools/i18n/arabic.py); the kit's text renderer draws
// right-to-left lines in visual order (ui/kit/text/kit_bidi.cpp).

// Arabic with each letter as its joined form (Arabic Presentation Forms-B) and lam + alef as their ligature; the
// reading order is kept, the vowel marks (tashkeel) left out. Other text is left as it is.
std::string ShapeArabic(std::string_view utf8);

// UTF-8 <-> code points, for the script code.
std::u32string ToCodePoints(std::string_view utf8);
std::string ToUtf8(std::u32string_view text);

} // namespace infinity::core::i18n
