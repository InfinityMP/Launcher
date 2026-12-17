// The UI kit's design tokens (kit_theme.h): the two palettes and the contrast derivation.
// Ported from MKWMP (github.com/anarqz/mkwmp, launcher/src/Mkwmp.App/Themes/Colors.Light.xaml, Colors.Dark.xaml,
// Palette.cs and Controls/Buttons.cs GeneratedArt, commit 77bbef6), released under MIT in this repo by its author.
#include "kit_theme.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace kit {

// Infinity's colours, as its portal draws them: a night-blue page, indigo cards and the violet of its brand; the
// light one the same hues by day.
Palette BasePalette(Scheme scheme) {
    Palette p{};
    if (scheme == Scheme::Dark) {
        p.background = 0xFF070922, p.surface = 0xFF161A49, p.surface_alt = 0xFF0F1239, p.modal = 0xFF121540;
        p.text = 0xFFEEF0FF, p.text_muted = 0xFFB4B9E2, p.text_faint = 0xFF7D83B4;
        p.accent = 0xFFA08BFF, p.accent_soft = 0x33A08BFF, p.on_accent = 0xFF0B0B2A;
        p.rule = 0xFF23275A, p.bar = 0xFFEEF0FF;
        p.good = 0xFF3EE08F, p.warn = 0xFFFFC53D, p.bad = 0xFFFF5D6C;
        p.dim = 0xB3020310, p.focus_fill = 0xFF1F2360, p.track = 0xFF2B3070, p.knob = 0xFFFFFFFF;
        p.hover = 0x14A0AAFF, p.pressed = 0x26A0AAFF;
        p.glyph = 0xFFEEF0FF, p.on_glyph = 0xFF070922, p.toast = 0xFF1C2056, p.outline = 0xFF5C62A6;
    } else {
        p.background = 0xFFF1F2FA, p.surface = 0xFFFFFFFF, p.surface_alt = 0xFFE8EAF7, p.modal = 0xFFF7F8FD;
        p.text = 0xFF14183A, p.text_muted = 0xFF4E5480, p.text_faint = 0xFF9AA0C4;
        p.accent = 0xFF5B3FE0, p.accent_soft = 0x1F5B3FE0, p.on_accent = 0xFFFFFFFF;
        p.rule = 0xFFD6D9EE, p.bar = 0xFF14183A;
        p.good = 0xFF12A150, p.warn = 0xFFB86E00, p.bad = 0xFFD92D3F;
        p.dim = 0x7314183A, p.focus_fill = 0xFFFFFFFF, p.track = 0xFFD3D6EC, p.knob = 0xFFFFFFFF;
        p.hover = 0x0D14183A, p.pressed = 0x1A14183A;
        p.glyph = 0xFF14183A, p.on_glyph = 0xFFF1F2FA, p.toast = 0xFFFFFFFF, p.outline = 0xFF8D92B8;
    }
    return p;
}
float ContrastFactor(Contrast contrast) {
    switch (contrast) {
    case Contrast::Low: return 0.6f;
    case Contrast::High: return 1.5f;
    case Contrast::Higher: return 2.0f;
    default: return 1.0f;
    }
}

namespace {

int Channel(uint32_t c, int shift) { return static_cast<int>((c >> shift) & 0xFF); }
uint32_t Clamp8(double v) { return static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(v)), 0, 255)); }

uint32_t Mix(uint32_t a, uint32_t b, double t) {
    uint32_t out = a & 0xFF000000u;
    for (int shift = 0; shift <= 16; shift += 8) out |= Clamp8(Channel(a, shift) + (Channel(b, shift) - Channel(a, shift)) * t) << shift;
    return out;
}

} // namespace

double Luminance(uint32_t argb) {
    const auto lin = [](int v) {
        const double s = v / 255.0;
        return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(Channel(argb, 16)) + 0.7152 * lin(Channel(argb, 8)) + 0.0722 * lin(Channel(argb, 0));
}

double ContrastRatio(uint32_t a, uint32_t b) {
    const double x = Luminance(a), y = Luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

Palette DerivePalette(const Palette &base, double factor) {
    Palette p = base;
    uint32_t *const scaled[] = {&p.surface, &p.surface_alt, &p.modal, &p.focus_fill, &p.toast, &p.rule, &p.track, &p.outline};
    const uint32_t from[] = {base.surface, base.surface_alt, base.modal, base.focus_fill, base.toast, base.rule, base.track, base.outline};
    const uint32_t bg = base.background;
    // where the scaled colours would land: the background moves by what overflows
    uint32_t new_bg = bg & 0xFF000000u;
    for (int shift = 0; shift <= 16; shift += 8) {
        double over = 0, under = 0;
        for (uint32_t c : from) {
            const double v = Channel(bg, shift) + (Channel(c, shift) - Channel(bg, shift)) * factor;
            over = std::max(over, v - 255);
            under = std::max(under, -v);
        }
        const int move = static_cast<int>(std::ceil(under)) - static_cast<int>(std::ceil(over));
        new_bg |= Clamp8(Channel(bg, shift) + move) << shift;
    }
    p.background = new_bg;
    for (size_t i = 0; i < std::size(scaled); ++i) {
        uint32_t c = from[i] & 0xFF000000u;
        for (int shift = 0; shift <= 16; shift += 8)
            c |= Clamp8(Channel(new_bg, shift) + (Channel(from[i], shift) - Channel(bg, shift)) * factor) << shift;
        *scaled[i] = c;
    }
    p.hover = (base.hover & 0x00FFFFFFu) | (Clamp8(Channel(base.hover, 24) * factor) << 24);
    p.pressed = (base.pressed & 0x00FFFFFFu) | (Clamp8(Channel(base.pressed, 24) * factor) << 24);
    p.on_glyph = new_bg;

    const uint32_t grounds[] = {p.surface, p.surface_alt, p.modal, p.focus_fill, p.toast, new_bg};
    const uint32_t toward = Luminance(new_bg) < 0.5 ? 0xFFFFFFFFu : 0xFF000000u;
    const auto readable = [&grounds](uint32_t text) {
        for (uint32_t g : grounds)
            if (ContrastRatio(text, g) < 4.5) return false;
        return true;
    };
    uint32_t *const texts[] = {&p.text, &p.text_muted};
    const uint32_t text_from[] = {base.text, base.text_muted};
    for (size_t i = 0; i < std::size(texts); ++i) {
        uint32_t text = text_from[i];
        for (int step = 0; step <= 50 && !readable(text); ++step) text = Mix(text_from[i], toward, step * 0.02);
        *texts[i] = text;
    }
    return p;
}

Theme::Theme(Scheme scheme_, Contrast contrast_) : scheme(scheme_), contrast(contrast_) {
    pal = DerivePalette(BasePalette(scheme_), ContrastFactor(contrast_));
}

Stage FitStage(float px_w, float px_h, const Metrics &m) {
    Stage st;
    px_w = std::max(1.0f, px_w), px_h = std::max(1.0f, px_h);
    st.scale = px_h / m.stage_height * std::clamp(m.ui_scale, 0.5f, 2.0f);
    if (px_w / st.scale < m.min_stage_width) st.scale = px_w / m.min_stage_width;
    st.w = px_w / st.scale;
    st.h = px_h / st.scale;
    return st;
}

uint32_t Fnv1a(const char *text) {
    uint32_t hash = 2166136261u;
    for (const char *c = text ? text : ""; *c; ++c) hash = (hash ^ static_cast<unsigned char>(*c)) * 16777619u;
    return hash;
}

Gradient TileGradient(const char *seed) {
    static const Gradient gradients[] = {{0xFF2F6BFF, 0xFF19C3F2}, {0xFF7A4DFF, 0xFFFF6FB5}, {0xFFFF7A1A, 0xFFFFC233}, {0xFF10B981, 0xFF22D3EE},
                                         {0xFFF0443A, 0xFFFF9A3D}, {0xFF4338CA, 0xFF3B9BFF}, {0xFFEC4899, 0xFFFFA24D}, {0xFF0EA5A0, 0xFF9BDB3A}};
    const bool direct = seed && seed[0] == '#' && seed[1] >= '0' && seed[1] <= '9' && !seed[2];
    const uint32_t index = direct ? static_cast<uint32_t>(seed[1] - '0') : Fnv1a(seed);
    return gradients[index % std::size(gradients)];
}

uint32_t DiscColour(const char *name) {
    static const uint32_t discs[] = {0xFF2F6BFF, 0xFF7A4DFF, 0xFFE2498A, 0xFFF0443A, 0xFFF08A1A,
                                     0xFF12A86B, 0xFF0E9DB8, 0xFF5B5BD6, 0xFFC0399F, 0xFF4E8F2D};
    return discs[Fnv1a(name) % std::size(discs)];
}

} // namespace kit
