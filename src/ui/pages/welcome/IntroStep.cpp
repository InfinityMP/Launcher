#include "ui/pages/welcome/IntroStep.h"

#include <algorithm>

#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

constexpr float kNameEm = 96, kLogo = 116, kGap = 28, kPad = 36, kIconDisc = 36;

struct Point {
    const char *key, *icon;
};
constexpr Point kPoints[] = {{"signin.point.one", "shield"}, {"signin.point.games", "library"}, {"signin.point.friends", "friends"}};

float CardWidth(float x0, float x1) { return (x1 - x0 - 2 * kGap) / 3; }

} // namespace

std::string IntroStep::Name() const { return Fill(text_, "welcome.step.welcome"); }

std::string IntroStep::NextLabel() const { return Fill(text_, "welcome.start"); }

float IntroStep::Frame(kit::Ui &ui, float x0, float y, float x1, float view_h) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float cx = (x0 + x1) / 2, pitch_w = std::min(x1 - x0, 940.0f);
    const std::string pitch = Fill(text_, "signin.pitch");
    const float pitch_h = static_cast<float>(ui.Lines(kit::Weight::Regular, type.body, pitch, pitch_w).size()) * type.body_line;
    const float points_h = PointsHeight(ui, x0, x1);
    const float total = type.heading * kit::kLine + 6 + kNameEm * kit::kLine + 20 + pitch_h + 56 + points_h;

    // a little above the middle of the view, never above its top
    const float top = y + std::max(0.0f, (view_h - total) / 2 - 24);
    float at = top;
    at += welcome::CentredText(ui, kit::Weight::Regular, type.heading, cx, at, pal.accent, Fill(text_, "signin.welcome"), x1 - x0, type.heading * kit::kLine) + 6;
    Brand(ui, cx, at);
    at += kNameEm * kit::kLine + 20;
    welcome::CentredText(ui, kit::Weight::Regular, type.body, cx, at, pal.text_muted, pitch, pitch_w, type.body_line);
    at += pitch_h + 56;
    Points(ui, x0, at, x1, points_h);
    return top - y + total;
}

void IntroStep::Brand(kit::Ui &ui, float cx, float y) {
    const std::string name = Fill(text_, "app.name");
    const float name_w = ui.TextWidth(kit::Weight::ExtraBold, kNameEm, name), line = kNameEm * kit::kLine;
    const Picture logo = brand_.Logo();
    const float w = (logo ? kLogo + 14 : 0) + name_w;
    float x = cx - w / 2;
    if (logo) {
        ui.Image(logo.id, logo.w, logo.h, x, y + (line - kLogo) / 2, x + kLogo, y + (line + kLogo) / 2);
        x += kLogo + 14;
    }
    ui.Text(kit::Weight::ExtraBold, kNameEm, x, y, ui.theme.pal.text, name);
}

float IntroStep::PointsHeight(const kit::Ui &ui, float x0, float x1) const {
    const auto &type = ui.theme.type;
    const float text_w = CardWidth(x0, x1) - 2 * kPad;
    size_t lines = 1;
    for (const Point &p : kPoints) lines = std::max(lines, ui.Lines(kit::Weight::SemiBold, type.body, Fill(text_, p.key), text_w).size());
    return kPad + 2 * kIconDisc + 22 + static_cast<float>(lines) * type.body_line + kPad;
}

void IntroStep::Points(kit::Ui &ui, float x0, float y, float x1, float card_h) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float w = CardWidth(x0, x1);
    float x = x0;
    for (const Point &p : kPoints) {
        ui.RectFill(x, y, x + w, y + card_h, pal.surface, 20);
        ui.RectLine(x, y, x + w, y + card_h, pal.rule, 20, 2.5f);
        const float cx = x + w / 2, cy = y + kPad + kIconDisc;
        ui.Disc(cx, cy, kIconDisc, pal.accent_soft);
        ui.Icon(p.icon, cx - 20, cy - 20, 40, pal.accent, 2.4f);
        welcome::CentredText(ui, kit::Weight::SemiBold, type.body, cx, cy + kIconDisc + 22, pal.text, Fill(text_, p.key), w - 2 * kPad, type.body_line);
        x += w + kGap;
    }
}

} // namespace infinity::ui
