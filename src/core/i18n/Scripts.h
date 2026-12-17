#pragma once

#include <string>
#include <string_view>
#include <unordered_map>

namespace infinity::core::i18n {

// ImGui draws one glyph per character, left to right, and shapes nothing. The scripts that join or reorder letters
// are written for it here, as mkw-recomp does (tools/i18n/arabic.py, devanagari.py); the kit's text renderer draws
// right-to-left lines in visual order (ui/kit/text/kit_bidi.cpp).

// Arabic with each letter as its joined form (Arabic Presentation Forms-B) and lam + alef as their ligature; the
// reading order is kept, the vowel marks (tashkeel) left out. Other text is left as it is.
std::string ShapeArabic(std::string_view utf8);

// Hindi's syllables, each drawn as one glyph at a private-use code point (U+F100 onwards) of the syllable font
// (tools/i18n/devanagari_font.py writes both the font and the table).
class SyllableTable {
  public:
    // The table: "syllable<TAB>code point (hex)" lines; '#' starts a comment.
    static SyllableTable Parse(std::string_view tsv);

    // text with each Devanagari run cut into the table's syllables, longest first, each replaced by its code point.
    // A syllable missing from the table is left as it is (it shows as boxes: Missing finds it first).
    std::string Encode(std::string_view utf8) const;
    // The first part of text the table cannot cut ("" when it can cut all of it).
    std::string Missing(std::string_view utf8) const;
    bool Empty() const { return rows_.empty(); }

  private:
    // Cuts one Devanagari run; false at the first part it cannot (its offset in *bad).
    bool Cut(const std::u32string &run, std::u32string *out, size_t *bad) const;

    std::unordered_map<std::u32string, char32_t> rows_;
    size_t longest_ = 0;
};

// UTF-8 <-> code points, for the script code.
std::u32string ToCodePoints(std::string_view utf8);
std::string ToUtf8(std::u32string_view text);

} // namespace infinity::core::i18n
