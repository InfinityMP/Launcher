// Ported from mkw-recomp's tools/i18n/arabic.py (shape) and devanagari.py (encode), released under MIT by their
// author. The joined forms below are Unicode's own decompositions of U+FE70-FEFC, as arabic.py reads them.
#include "core/i18n/Scripts.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace infinity::core::i18n {

namespace {

struct Forms {
    char32_t base, isolated, final, initial, medial; // 0: no such form
};

// base, isolated, final, initial, medial
constexpr Forms kForms[] = {
    {0x0621, 0xFE80, 0, 0, 0},           {0x0622, 0xFE81, 0xFE82, 0, 0},      {0x0623, 0xFE83, 0xFE84, 0, 0},
    {0x0624, 0xFE85, 0xFE86, 0, 0},      {0x0625, 0xFE87, 0xFE88, 0, 0},      {0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C},
    {0x0627, 0xFE8D, 0xFE8E, 0, 0},      {0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92}, {0x0629, 0xFE93, 0xFE94, 0, 0},
    {0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98}, {0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C}, {0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0},
    {0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4}, {0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8}, {0x062F, 0xFEA9, 0xFEAA, 0, 0},
    {0x0630, 0xFEAB, 0xFEAC, 0, 0},      {0x0631, 0xFEAD, 0xFEAE, 0, 0},      {0x0632, 0xFEAF, 0xFEB0, 0, 0},
    {0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4}, {0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8}, {0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC},
    {0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0}, {0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4}, {0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8},
    {0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC}, {0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0}, {0x0640, 0x0640, 0x0640, 0x0640, 0x0640},
    {0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4}, {0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8}, {0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC},
    {0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0}, {0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4}, {0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8},
    {0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC}, {0x0648, 0xFEED, 0xFEEE, 0, 0},      {0x0649, 0xFEEF, 0xFEF0, 0, 0},
    {0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4},
};

// lam + this alef: isolated, final
struct LamAlef {
    char32_t alef, isolated, final;
};
constexpr LamAlef kLamAlef[] = {{0x0622, 0xFEF5, 0xFEF6}, {0x0623, 0xFEF7, 0xFEF8}, {0x0625, 0xFEF9, 0xFEFA}, {0x0627, 0xFEFB, 0xFEFC}};
constexpr char32_t kLam = 0x0644;

const Forms *FormsOf(char32_t c) {
    const auto it = std::lower_bound(std::begin(kForms), std::end(kForms), c, [](const Forms &f, char32_t v) { return f.base < v; });
    return it != std::end(kForms) && it->base == c ? it : nullptr;
}

const LamAlef *LamAlefOf(char32_t alef) {
    for (const LamAlef &l : kLamAlef)
        if (l.alef == alef) return &l;
    return nullptr;
}

bool JoinsNext(char32_t c) {
    const Forms *f = FormsOf(c);
    return f && f->initial;
}
bool JoinsPrev(char32_t c) {
    const Forms *f = FormsOf(c);
    return f && f->final;
}
// the marks over and under a letter (harakat, superscript alef): a join sees through them
bool Transparent(char32_t c) { return (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x06D6 && c <= 0x06ED); }

bool IsDevanagari(char32_t c) { return (c >= 0x0900 && c <= 0x097F) || (c >= 0xA8E0 && c <= 0xA8FF); }

} // namespace

std::u32string ToCodePoints(std::string_view s) {
    std::u32string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const auto b = static_cast<unsigned char>(s[i]);
        const size_t n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
        if (!n || i + n > s.size()) { // not UTF-8: kept as its byte
            out.push_back(b);
            ++i;
            continue;
        }
        char32_t c = n == 1 ? b : b & (0x7Fu >> n);
        for (size_t k = 1; k < n; ++k) c = (c << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        out.push_back(c);
        i += n;
    }
    return out;
}

std::string ToUtf8(std::u32string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char32_t c : text) {
        if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xC0 | (c >> 6));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            out += static_cast<char>(0xE0 | (c >> 12));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (c >> 18));
            out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (c & 0x3F));
        }
    }
    return out;
}

std::string ShapeArabic(std::string_view utf8) {
    const std::u32string in = ToCodePoints(utf8);
    if (std::none_of(in.begin(), in.end(), [](char32_t c) { return FormsOf(c) != nullptr; })) return std::string(utf8);
    // the letter before i and after i that a join sees (marks skipped); 0 when none
    auto before = [&](size_t i) -> char32_t {
        while (i-- > 0)
            if (!Transparent(in[i])) return in[i];
        return 0;
    };
    auto after = [&](size_t i, size_t *at) -> char32_t {
        for (size_t k = i + 1; k < in.size(); ++k)
            if (!Transparent(in[k])) {
                if (at) *at = k;
                return in[k];
            }
        return 0;
    };
    std::u32string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        const char32_t c = in[i];
        // the vowel marks (tashkeel): interface text goes without them, and the font has no combining forms
        if (c >= 0x064B && c <= 0x0652) continue;
        const Forms *forms = FormsOf(c);
        if (!forms) {
            out.push_back(c);
            continue;
        }
        const char32_t prev = before(i);
        const bool joined_before = prev && JoinsNext(prev) && JoinsPrev(c);
        size_t next_at = 0;
        const char32_t next = after(i, &next_at);
        if (c == kLam && next) {
            if (const LamAlef *la = LamAlefOf(next)) { // one glyph, which joins only before it
                out.push_back(joined_before ? la->final : la->isolated);
                for (size_t k = i + 1; k < next_at; ++k) // the marks between them stay, the vowel marks aside
                    if (in[k] < 0x064B || in[k] > 0x0652) out.push_back(in[k]);
                i = next_at;
                continue;
            }
        }
        const bool joined_after = next && JoinsNext(c) && JoinsPrev(next);
        char32_t form = joined_before && joined_after ? forms->medial
                        : joined_before               ? forms->final
                        : joined_after                ? forms->initial
                                                      : forms->isolated;
        out.push_back(form ? form : forms->isolated);
    }
    return ToUtf8(out);
}

SyllableTable SyllableTable::Parse(std::string_view tsv) {
    SyllableTable t;
    size_t at = 0;
    while (at < tsv.size()) {
        size_t end = tsv.find('\n', at);
        if (end == std::string_view::npos) end = tsv.size();
        std::string_view line = tsv.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const size_t tab = line.find('\t');
        if (line.empty() || line.front() == '#' || tab == std::string_view::npos) continue;
        const std::u32string syllable = ToCodePoints(line.substr(0, tab));
        const std::string hex(line.substr(tab + 1));
        const char32_t cp = static_cast<char32_t>(std::strtoul(hex.c_str(), nullptr, 16));
        if (syllable.empty() || !cp) continue;
        t.longest_ = std::max(t.longest_, syllable.size());
        t.rows_[syllable] = cp;
    }
    return t;
}

bool SyllableTable::Cut(const std::u32string &run, std::u32string *out, size_t *bad) const {
    for (size_t i = 0; i < run.size();) {
        bool found = false;
        for (size_t n = std::min(longest_, run.size() - i); n > 0; --n) {
            const auto it = rows_.find(run.substr(i, n));
            if (it == rows_.end()) continue;
            if (out) out->push_back(it->second);
            i += n;
            found = true;
            break;
        }
        if (!found) {
            if (bad) *bad = i;
            return false;
        }
    }
    return true;
}

std::string SyllableTable::Encode(std::string_view utf8) const {
    const std::u32string in = ToCodePoints(utf8);
    if (rows_.empty() || std::none_of(in.begin(), in.end(), IsDevanagari)) return std::string(utf8);
    std::u32string out;
    for (size_t i = 0; i < in.size();) {
        if (!IsDevanagari(in[i])) {
            out.push_back(in[i++]);
            continue;
        }
        size_t end = i;
        while (end < in.size() && IsDevanagari(in[end])) ++end;
        const std::u32string run = in.substr(i, end - i);
        std::u32string cut;
        if (Cut(run, &cut, nullptr)) out += cut;
        else out += run;
        i = end;
    }
    return ToUtf8(out);
}

std::string SyllableTable::Missing(std::string_view utf8) const {
    const std::u32string in = ToCodePoints(utf8);
    for (size_t i = 0; i < in.size();) {
        if (!IsDevanagari(in[i])) {
            ++i;
            continue;
        }
        size_t end = i;
        while (end < in.size() && IsDevanagari(in[end])) ++end;
        const std::u32string run = in.substr(i, end - i);
        size_t bad = 0;
        if (!Cut(run, nullptr, &bad)) return ToUtf8(run);
        i = end;
    }
    return "";
}

} // namespace infinity::core::i18n
