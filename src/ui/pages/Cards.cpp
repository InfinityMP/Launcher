#include "ui/pages/Cards.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>

#include "core/online/PortalApi.h"

namespace infinity::ui::cards {

uint32_t Mix(uint32_t a, uint32_t b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    uint32_t out = a & 0xFF000000u;
    for (int shift = 0; shift <= 16; shift += 8) {
        const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
        out |= static_cast<uint32_t>(std::lround(x + (y - x) * t)) << shift;
    }
    return out;
}

uint32_t WithAlpha(uint32_t argb, float alpha) {
    return (argb & 0x00FFFFFFu) | (static_cast<uint32_t>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255)) << 24);
}

uint32_t OnColour(uint32_t fill) { return kit::Luminance(fill) > 0.32 ? 0xFF101226u : 0xFFFFFFFFu; }

kit::Reply Card(kit::Ui &ui, const std::string &id, const kit::Rect &r, uint32_t fill, uint32_t outline, float radius, unsigned flags, bool wash) {
    kit::Reply reply;
    if (!id.empty()) {
        reply = ui.Stop(id, r, flags);
        if (reply.focused) ui.FocusRing(r.x0 - 8, r.y0 - 8, r.x1 + 8, r.y1 + 8, radius + 8, 0, ui.theme.m.ring);
    }
    ui.RectFill(r.x0, r.y0, r.x1, r.y1, fill, radius);
    if (outline >> 24) ui.RectLine(r.x0, r.y0, r.x1, r.y1, outline, radius, 2.5f);
    if (!id.empty() && wash) ui.HoverFill(id, r.x0, r.y0, r.x1, r.y1, radius);
    reply.w = r.W(), reply.h = r.H();
    return reply;
}

namespace {
constexpr float kMarkGap = 8;
float MarkSize(const Chip &c) { return c.height * 0.55f; }
} // namespace

float ChipWidth(const kit::Ui &ui, const Chip &c) {
    float w = ui.TextWidth(c.weight, c.em, c.text) + c.height * 0.75f;
    if (c.face.Set()) w += c.height - 8;
    else if (c.dot) w += 18;
    if (*c.mark) w += MarkSize(c) + kMarkGap;
    return w;
}

kit::Rect ChipMark(const kit::Ui &ui, const Chip &c, float x, float y) {
    const float size = MarkSize(c), x1 = x + ChipWidth(ui, c) - c.height * 0.375f + 2, y0 = y + (c.height - size) / 2;
    return {x1 - size, y0, x1, y0 + size};
}

float DrawChip(kit::Ui &ui, const Chip &c, float x, float y) {
    const float w = ChipWidth(ui, c), h = c.height;
    ui.RectFill(x, y, x + w, y + h, c.fill, h / 2);
    float tx = x + h * 0.375f;
    if (c.face.Set()) {
        ui.DrawArt(c.face, x + 4, y + 4, h - 8);
        tx = x + h + 2;
    } else if (c.dot) {
        ui.Disc(tx + 5, y + h / 2, 5, c.dot);
        tx += 18;
    }
    ui.Text(c.weight, c.em, tx, y + (h - c.em * kit::kLine) / 2, c.fg, c.text);
    if (*c.mark) {
        const kit::Rect at = ChipMark(ui, c, x, y);
        ui.IconFill(c.mark, at.x0, at.y0, at.W(), Mix(c.fg, c.fill, 0.25f), c.fill);
    }
    return w;
}

uint32_t GradeHue(const std::string &grade) {
    switch (grade.empty() ? 'C' : grade[0]) {
    case 'S': return 0xFFEC3FAE;
    case 'A': return 0xFFE27C12;
    case 'B': return 0xFF25B886;
    default: return 0xFF3F97F0;
    }
}

float DrawGrade(kit::Ui &ui, const std::string &grade, float x, float cy, float em) {
    if (grade.empty()) return 0;
    const auto &pal = ui.theme.pal;
    const uint32_t hue = GradeHue(grade);
    const bool dark = kit::Luminance(pal.background) < 0.3;
    const float h = em * 1.5f, w = std::max(h * 1.3f, ui.TextWidth(kit::Weight::ExtraBold, em, grade) + em);
    ui.RectFill(x, cy - h / 2, x + w, cy + h / 2, Mix(pal.surface, hue, dark ? 0.34f : 0.18f), h * 0.3f);
    ui.RectLine(x, cy - h / 2, x + w, cy + h / 2, WithAlpha(hue, 0.6f), h * 0.3f, 1.5f);
    const float tw = ui.TextWidth(kit::Weight::ExtraBold, em, grade);
    ui.Text(kit::Weight::ExtraBold, em, x + (w - tw) / 2, cy - em * kit::kLine / 2, dark ? Mix(hue, 0xFFFFFFFF, 0.58f) : Mix(hue, 0xFF000000, 0.25f),
            grade);
    return w;
}

std::string Thousands(int64_t value) {
    std::string digits = std::to_string(std::abs(value)), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return value < 0 ? "-" + out : out;
}

std::string Amount(int64_t value, bool time) {
    if (!time) return Thousands(value);
    constexpr int64_t kHour = 3'600'000;
    if (value < kHour) return core::online::RaceTime(static_cast<int>(std::max<int64_t>(value, 0)));
    return std::format("{}:{:02}:{:02}", Thousands(value / kHour), value / 60'000 % 60, value / 1000 % 60);
}

void NewsDot(kit::Ui &ui, const kit::Rect &pill) {
    const float r = 8, edge = 3, cx = pill.x1 - 17, cy = pill.y0 + 13;
    ui.RectFill(cx - r - edge, cy - r - edge, cx + r + edge, cy + r + edge, ui.theme.pal.background, r + edge);
    ui.RectFill(cx - r, cy - r, cx + r, cy + r, ui.theme.pal.bad, r);
}

void StateChip(kit::Ui &ui, const std::string &text, uint32_t dot, float x, float y, float max) {
    const auto &pal = ui.theme.pal;
    const float em = 20, h = 36, inner = h * 0.375f + 18;
    const float w = std::min(max, ui.TextWidth(kit::Weight::SemiBold, em, text) + inner + h * 0.375f);
    ui.RectFill(x, y, x + w, y + h, Mix(pal.surface_alt, pal.text, 0.06f), h / 2);
    ui.Disc(x + h * 0.375f + 5, y + h / 2, 5, dot);
    ui.TextFit(kit::Weight::SemiBold, em, x + inner, y + (h - em * kit::kLine) / 2, pal.text_muted, text, w - inner - h * 0.3f);
}

namespace {
constexpr float kCoverName = 26, kCoverChip = 36, kCoverRadius = 20;
float ArtHeight(float width) { return width * 1.5f; }
} // namespace

float CoverHeight(float width) { return ArtHeight(width) + 16 + kCoverName * kit::kLine + 10 + kCoverChip + 18; }

void NewGlow(kit::Ui &ui, const kit::Rect &r, uint32_t accent, float radius) {
    const float breath = 0.5f + 0.5f * std::sin(static_cast<float>(ui.Now() % 2600) / 2600 * 6.2831853f);
    ui.Glow(r.x0, r.y0, r.x1, r.y1, radius, 38 + 14 * breath, accent, 0.72f + 0.28f * breath);
}

float NewPill(kit::Ui &ui, const std::string &text, float x, float y, float em) {
    const float h = em * 2, star = em * 1.05f, w = ui.TextWidth(kit::Weight::ExtraBold, em, text) + star + em * 1.5f;
    ui.RectGradient(x, y, x + w, y + h, 0xFF2F74FF, 0xFFE0479E, h / 2);
    ui.IconFill("fill.star", x + em * 0.55f, y + (h - star) / 2, star, 0xFFFFFFFF, 0);
    ui.Text(kit::Weight::ExtraBold, em, x + em * 0.7f + star, y + (h - em * kit::kLine) / 2, 0xFFFFFFFF, text);
    return w;
}

kit::Reply DrawCover(kit::Ui &ui, const Cover &c, float x, float y, float width) {
    const auto &pal = ui.theme.pal;
    const float ih = ArtHeight(width), h = CoverHeight(width);
    const kit::Reply reply = Card(ui, c.id, kit::Rect{x, y, x + width, y + h}, pal.surface, WithAlpha(pal.rule, 1), kCoverRadius, c.flags);
    if (c.image && c.image_w > 0 && c.image_h > 0) {
        ui.Image(c.image, c.image_w, c.image_h, x, y, x + width, y + ih, kCoverRadius, 1, ImDrawFlags_RoundCornersTop);
        if (c.faded) ui.RectFill(x, y, x + width, y + ih, pal.background, kCoverRadius, 0.55f, ImDrawFlags_RoundCornersTop);
    } else {
        ui.RectFill(x, y, x + width, y + ih, Mix(pal.surface_alt, pal.text, 0.05f), kCoverRadius, 1, ImDrawFlags_RoundCornersTop);
        ui.Icon(c.icon, x + (width - 56) / 2, y + (ih - 56) / 2, 56, pal.text_faint, 2.0f);
    }
    if (!c.badge.empty()) {
        const float bw = ui.TextWidth(kit::Weight::Bold, 20, c.badge) + 32, bx1 = x + width - 14, by = y + 14;
        ui.RectFill(bx1 - bw, by, bx1, by + 40, 0xF2FFFFFF, 20);
        ui.Text(kit::Weight::Bold, 20, bx1 - bw + 16, by + (40 - 20 * kit::kLine) / 2, 0xFF2B2B2B, c.badge);
    }
    if (!c.fresh.empty()) NewPill(ui, c.fresh, x + 14, y + 14);
    if (!c.mark.empty()) {
        const kit::Rect at = ui.MarkPill(c.mark, x + 14, y + ih - 14 - 38 - (c.progress >= 0 ? 20 : 0), 19);
        if (!c.mark_tip.empty() && (ui.HoveredAt(c.id, at) || (c.mark_told && reply.focused))) ui.ShowMarkTip(c.mark_tip, at);
    }
    if (c.progress >= 0) {
        const float sx0 = x + 16, sx1 = x + width - 16, sy = y + ih - 22;
        ui.RectFill(sx0, sy, sx1, sy + 8, 0x66000000, 4);
        const float fill = (sx1 - sx0) * std::clamp(c.progress, 0.0f, 1.0f);
        if (fill >= 8) ui.RectFill(sx0, sy, sx0 + fill, sy + 8, 0xFFFFFFFF, 4);
    }
    const float tx0 = x + 16, tx1 = x + width - 16;
    float ty = y + ih + 16;
    ui.TextFit(kit::Weight::SemiBold, kCoverName, tx0, ty, pal.text, c.name, tx1 - tx0);
    ty += kCoverName * kit::kLine + 10;
    if (!c.state.empty()) StateChip(ui, c.state, c.dot ? c.dot : pal.text_faint, tx0, ty, tx1 - tx0);
    return reply;
}

} // namespace infinity::ui::cards