#include "ui/pages/Cards.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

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

kit::Reply Card(kit::Ui &ui, const std::string &id, const kit::Rect &r, uint32_t fill, uint32_t outline, float radius, unsigned flags) {
    kit::Reply reply;
    if (!id.empty()) {
        reply = ui.Stop(id, r, flags);
        if (reply.focused) ui.FocusRing(r.x0 - 8, r.y0 - 8, r.x1 + 8, r.y1 + 8, radius + 8, 0, ui.theme.m.ring);
    }
    ui.RectFill(r.x0, r.y0, r.x1, r.y1, fill, radius);
    if (outline >> 24) ui.RectLine(r.x0, r.y0, r.x1, r.y1, outline, radius, 2.5f);
    if (!id.empty()) ui.HoverFill(id, r.x0, r.y0, r.x1, r.y1, radius);
    reply.w = r.W(), reply.h = r.H();
    return reply;
}

float ChipWidth(const kit::Ui &ui, const Chip &c) {
    float w = ui.TextWidth(c.weight, c.em, c.text) + c.height * 0.75f;
    if (c.face.Set()) w += c.height - 8;
    else if (c.dot) w += 18;
    return w;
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

std::string Thousands(int value) {
    std::string digits = std::to_string(std::abs(value)), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return value < 0 ? "-" + out : out;
}

} // namespace infinity::ui::cards
