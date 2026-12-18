#include "ui/pages/Toolbar.h"

#include <algorithm>

#include "ui/pages/Cards.h"

namespace infinity::ui::toolbar {

namespace {

constexpr float kPad = 22, kEm = 24, kRadius = 12, kOff = 0.38f;
constexpr float kSwitchW = 76; // the kit's switch

} // namespace

kit::ButtonSpec Small(const std::string &id, const std::string &icon, const std::string &label, bool enabled) {
    kit::ButtonSpec b;
    b.id = id, b.icon = icon, b.label = label;
    b.kind = kit::ButtonKind::Secondary;
    b.height = kHeight, b.pad = kPad, b.em = kEm, b.min_width = 0, b.radius = kRadius;
    b.enabled = enabled;
    return b;
}

float SwitchWidth(const kit::Ui &ui, const std::string &label) {
    return kPad + ui.TextWidth(kit::Weight::SemiBold, kEm, label) + 18 + kSwitchW + 12;
}

kit::Reply Switch(kit::Ui &ui, const std::string &id, const std::string &label, bool *on, float x, float y, bool enabled) {
    const auto &p = ui.theme.pal;
    const float w = SwitchWidth(ui, label), h = kHeight, a = enabled ? 1.0f : kOff;
    if (enabled) ui.HoverFill(id, x, y, x + w, y + h, kRadius);
    ui.RectLine(x, y, x + w, y + h, p.outline, kRadius, ui.theme.m.outline, a);
    if (enabled && ui.Focused(id)) ui.FocusRing(x, y, x + w, y + h, kRadius, p.focus_fill, ui.theme.m.ring);
    ui.Text(kit::Weight::SemiBold, kEm, x + kPad, y + (h - kEm * kit::kLine) / 2, p.text, label, a);
    ui.Switch(id, x + w - 12 - kSwitchW, y + h / 2, on && *on, a);
    kit::Reply reply;
    if (enabled) reply = ui.Stop(id, kit::Rect{x, y, x + w, y + h});
    if (reply.activated && on) {
        *on = !*on;
        reply.changed = true;
    }
    reply.w = w, reply.h = h;
    return reply;
}

kit::Reply SearchField(kit::Ui &ui, const kit::TextSpec &t, std::string *value, float x0, float y, float x1) {
    const auto &p = ui.theme.pal;
    const float h = kHeight, a = t.enabled ? 1.0f : kOff, radius = ui.theme.m.radius_control;
    const kit::Rect box{x0, y, x1, y + h};
    const kit::KeyboardResult res = ui.PollKeyboard(t.id, &box);
    kit::Reply reply = ui.Stop(t.id, box, t.enabled ? 0u : kit::kStopInert);
    if (res.state == kit::KeyboardResult::Accepted && value && *value != res.text) {
        *value = res.text;
        reply.changed = true;
    }
    ui.RectFill(x0, y, x1, y + h, p.surface, radius, a);
    if (t.enabled) ui.HoverFill(t.id, x0, y, x1, y + h, radius);
    ui.RectLine(x0, y, x1, y + h, res.state == kit::KeyboardResult::Open ? p.accent : p.outline, radius, ui.theme.m.outline, a);
    if (reply.focused) ui.FocusRing(x0, y, x1, y + h, radius, 0, ui.theme.m.ring);
    const float icon = 30, tx = x0 + 18 + icon + 14;
    ui.Icon("search", x0 + 18, y + (h - icon) / 2, icon, p.text_muted, 2.2f, a);
    const std::string &text = value ? *value : std::string();
    ui.TextFit(kit::Weight::Regular, kEm, tx, y + (h - kEm * kit::kLine) / 2, text.empty() ? p.text_faint : p.text, text.empty() ? t.placeholder : text,
               std::max(10.0f, x1 - 18 - tx), a);
    if (reply.activated && t.enabled) {
        kit::KeyboardSpec k;
        k.owner = t.id;
        k.title = t.title.empty() ? t.label : t.title;
        k.rule = t.rule;
        k.text = text;
        k.charset = t.charset;
        k.max_length = t.max_length;
        k.min_length = t.min_length;
        k.anchor = box, k.anchor_em = kEm, k.anchor_inset = tx - x0;
        ui.OpenKeyboard(k);
    }
    reply.w = x1 - x0, reply.h = h;
    return reply;
}

float SubTabs(kit::Ui &ui, const std::string &group, const std::vector<SubTab> &tabs, int *shown, uint32_t accent, float x0, float y) {
    const auto &p = ui.theme.pal;
    const float h = 52, icon = 26, em = 23;
    float x = x0;
    ui.BeginGroup(group);
    for (size_t i = 0; i < tabs.size(); ++i) {
        const SubTab &t = tabs[i];
        const bool on = shown && *shown == static_cast<int>(i);
        const float w = 22 + icon + 10 + ui.TextWidth(kit::Weight::Bold, em, t.label) + 26;
        const kit::Rect r{x, y, x + w, y + h};
        const kit::Reply reply = cards::Card(ui, t.id, r, on ? cards::Mix(p.surface, accent, 0.18f) : 0, on ? cards::WithAlpha(accent, 0.5f) : 0, h / 2);
        if ((reply.activated || reply.focused) && !on && shown) *shown = static_cast<int>(i);
        ui.Icon(t.icon, x + 22, y + (h - icon) / 2, icon, on ? cards::Mix(accent, p.text, 0.25f) : p.text_muted, 2.2f);
        ui.Text(kit::Weight::Bold, em, x + 22 + icon + 10, y + (h - em * kit::kLine) / 2, on ? p.text : p.text_muted, t.label);
        x += w + 10;
    }
    ui.EndGroup();
    return h + 28;
}

} // namespace infinity::ui::toolbar
