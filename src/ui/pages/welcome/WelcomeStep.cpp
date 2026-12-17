#include "ui/pages/welcome/WelcomeStep.h"

#include <algorithm>

#include "ui/pages/Cards.h"

namespace infinity::ui::welcome {

float CentredText(kit::Ui &ui, kit::Weight weight, float em, float cx, float y, uint32_t colour, const std::string &text, float max, float line_h) {
    const std::vector<std::string> lines = ui.Lines(weight, em, text, max);
    for (size_t i = 0; i < lines.size(); ++i)
        ui.Text(weight, em, cx - ui.TextWidth(weight, em, lines[i]) / 2, y + static_cast<float>(i) * line_h, colour, lines[i]);
    return static_cast<float>(lines.size()) * line_h;
}

float Heading(kit::Ui &ui, const std::string &title, const std::string &body, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float cx = (x0 + x1) / 2, max = std::min(x1 - x0, 920.0f);
    float h = CentredText(ui, kit::Weight::Bold, type.title, cx, y, pal.text, title, max, type.title * kit::kLine);
    if (!body.empty()) h += 14 + CentredText(ui, kit::Weight::Regular, type.body, cx, y + h + 14, pal.text_muted, body, max, type.body_line);
    return h;
}

kit::Reply ChoiceCard(kit::Ui &ui, const std::string &id, const kit::Rect &r, bool chosen) {
    const auto &pal = ui.theme.pal;
    const kit::Reply reply = cards::Card(ui, id, r, pal.surface, chosen ? 0u : pal.rule, 20, chosen ? kit::kStopDefault : 0u);
    if (chosen) ui.RectLine(r.x0, r.y0, r.x1, r.y1, pal.accent, 20, 3.5f);
    return reply;
}

void ChosenTick(kit::Ui &ui, float cx, float cy) {
    ui.Disc(cx, cy, 18, ui.theme.pal.accent);
    ui.Icon("check", cx - 11, cy - 11, 22, ui.theme.pal.on_accent, 3.0f);
}

} // namespace infinity::ui::welcome
