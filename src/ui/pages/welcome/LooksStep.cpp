#include "ui/pages/welcome/LooksStep.h"

#include <algorithm>
#include <iterator>
#include <string>

#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

using Mode = IAppearance::Mode;

constexpr float kGap = 28, kInset = 14;
constexpr int kQuick[] = {80, 100, 125}; // besides automatic: a desktop's, a handheld's, a television's

// A rectangle in two colours, left of mid and right of it (one of them when mid is past an edge).
void Split(kit::Ui &ui, const kit::Rect &r, float mid, uint32_t left, uint32_t right, float radius) {
    if (mid >= r.x1) {
        ui.RectFill(r.x0, r.y0, r.x1, r.y1, left, radius);
    } else if (mid <= r.x0) {
        ui.RectFill(r.x0, r.y0, r.x1, r.y1, right, radius);
    } else {
        ui.RectFill(r.x0, r.y0, mid, r.y1, left, radius, 1, ImDrawFlags_RoundCornersLeft);
        ui.RectFill(mid, r.y0, r.x1, r.y1, right, radius, 1, ImDrawFlags_RoundCornersRight);
    }
}

// A small launcher (a title, three tiles, the dock) in the left palette left of mid and the right one right of it.
void MiniLauncher(kit::Ui &ui, const kit::Rect &r, float mid, const kit::Palette &left, const kit::Palette &right) {
    const float w = r.W(), pad = w * 0.07f, gap = w * 0.04f;
    Split(ui, r, mid, left.background, right.background, 12);
    const float hy = r.y0 + pad;
    Split(ui, {r.x0 + pad, hy, r.x0 + pad + w * 0.08f, hy + 10}, mid, left.accent, right.accent, 5);
    Split(ui, {r.x0 + pad + w * 0.08f + 10, hy, r.x0 + pad + w * 0.38f, hy + 10}, mid, left.text_faint, right.text_faint, 5);

    const float dock_h = 18, dock_y = r.y1 - pad * 0.7f - dock_h;
    const float ty = hy + 10 + pad * 0.8f, tile_w = (w - 2 * pad - 2 * gap) / 3, tile_h = std::max(10.0f, dock_y - pad * 0.6f - ty);
    for (int i = 0; i < 3; ++i) {
        const float tx = r.x0 + pad + static_cast<float>(i) * (tile_w + gap);
        Split(ui, {tx, ty, tx + tile_w, ty + tile_h}, mid, i == 0 ? left.accent : left.surface, i == 0 ? right.accent : right.surface, 8);
    }
    const float cx = (r.x0 + r.x1) / 2, dock_w = w * 0.34f;
    Split(ui, {cx - dock_w / 2, dock_y, cx + dock_w / 2, dock_y + dock_h}, mid, left.surface_alt, right.surface_alt, dock_h / 2);
    for (int i = -1; i <= 1; ++i) {
        const float dx = cx + static_cast<float>(i) * dock_w * 0.25f;
        ui.Disc(dx, dock_y + dock_h / 2, 4, dx < mid ? left.text_faint : right.text_faint);
    }
}

} // namespace

std::string LooksStep::Name() const { return Fill(text_, "launcher.settings.cat.appearance"); }

std::string LooksStep::NextLabel() const { return Fill(text_, "signin.continue"); }

float LooksStep::Frame(kit::Ui &ui, float x0, float y, float x1, float) {
    const float top = y;
    y += welcome::Heading(ui, Fill(text_, "welcome.looks.title"), Fill(text_, "welcome.looks.body"), x0, y, x1) + 8;
    y += ui.Section(Fill(text_, "launcher.settings.appearance"), x0, y, x1, 16) + 22;
    y += Themes(ui, x0, y, x1);
    y += ui.Section(Fill(text_, "launcher.settings.size"), x0, y, x1, 28) + 22;
    y += Sizes(ui, x0, y, x1);
    return y - top;
}

float LooksStep::Themes(kit::Ui &ui, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const kit::Palette dark = kit::Theme(kit::Scheme::Dark, kit::Contrast::Normal).pal;
    const kit::Palette light = kit::Theme(kit::Scheme::Light, kit::Contrast::Normal).pal;
    const std::string now = Fill(text_, appearance_.SystemMode() == Mode::Light ? "launcher.settings.appearance.light" : "launcher.settings.appearance.dark");
    const struct {
        Mode mode;
        const char *id, *icon;
        std::string name;
    } themes[] = {{Mode::System, "welcome.theme.system", "computer", Fill(text_, "launcher.settings.appearance.system", {{"mode", now}})},
                  {Mode::Dark, "welcome.theme.dark", "moon", Fill(text_, "launcher.settings.appearance.dark")},
                  {Mode::Light, "welcome.theme.light", "sun", Fill(text_, "launcher.settings.appearance.light")}};

    const float w = (x1 - x0 - 2 * kGap) / 3, preview_h = (w - 2 * kInset) * 0.5f, label_h = 66, h = kInset + preview_h + label_h;
    const float em = 28;
    float x = x0;
    for (const auto &t : themes) {
        const kit::Rect card{x, y, x + w, y + h};
        const bool chosen = appearance_.Chosen() == t.mode;
        const kit::Reply reply = welcome::ChoiceCard(ui, t.id, card, chosen);
        const kit::Rect preview{x + kInset, y + kInset, x + w - kInset, y + kInset + preview_h};
        // System: half dark, half light
        const float mid = t.mode == Mode::System ? (preview.x0 + preview.x1) / 2 : t.mode == Mode::Dark ? preview.x1 : preview.x0;
        MiniLauncher(ui, preview, mid, dark, light);

        const float name_max = w - 2 * kInset - 48;
        const float name_w = std::min(name_max, ui.TextWidth(kit::Weight::SemiBold, em, t.name)), row_w = 32 + 14 + name_w;
        const float lx = x + (w - row_w) / 2, cy = preview.y1 + label_h / 2;
        ui.Icon(t.icon, lx, cy - 16, 32, chosen ? pal.accent : pal.text_muted, 2.2f);
        ui.TextFit(kit::Weight::SemiBold, em, lx + 46, cy - em * kit::kLine / 2, pal.text, t.name, name_max);
        if (chosen) welcome::ChosenTick(ui, preview.x1 - 26, preview.y0 + 26);
        if (reply.activated && !chosen) appearance_.Choose(t.mode);
        x += w + kGap;
    }
    return h;
}

std::vector<int> LooksStep::QuickSizes() const {
    std::vector<int> out{0};
    for (const int percent : size_.Options())
        if (std::find(std::begin(kQuick), std::end(kQuick), percent) != std::end(kQuick) || percent == size_.Chosen()) out.push_back(percent);
    return out;
}

float LooksStep::Sizes(kit::Ui &ui, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const std::vector<int> sizes = QuickSizes();
    const float n = static_cast<float>(sizes.size()), w = (x1 - x0 - kGap * (n - 1)) / n, h = 140;
    const float sample_h = 86, label_em = ui.theme.type.caption;
    float x = x0;
    for (const int percent : sizes) {
        const kit::Rect card{x, y, x + w, y + h};
        const bool chosen = size_.Chosen() == percent;
        const kit::Reply reply = welcome::ChoiceCard(ui, "welcome.size." + std::to_string(percent), card, chosen);
        // "Aa" at the size it stands for
        const int shown = percent == 0 ? size_.Automatic() : percent;
        const float em = 46 * static_cast<float>(shown) / 100;
        const float aa_w = ui.TextWidth(kit::Weight::ExtraBold, em, "Aa");
        ui.Text(kit::Weight::ExtraBold, em, x + (w - aa_w) / 2, y + 12 + (sample_h - em * kit::kLine) / 2, chosen ? pal.accent : pal.text, "Aa");
        const std::string label =
            percent == 0 ? Fill(text_, "launcher.settings.size.auto", {{"percent", std::to_string(size_.Automatic())}}) : std::to_string(percent) + "%";
        const float label_max = w - 2 * kInset, label_w = std::min(label_max, ui.TextWidth(kit::Weight::SemiBold, label_em, label));
        ui.TextFit(kit::Weight::SemiBold, label_em, x + (w - label_w) / 2, y + 12 + sample_h, chosen ? pal.text : pal.text_muted, label, label_max);
        if (chosen) welcome::ChosenTick(ui, card.x1 - 28, card.y0 + 28);
        if (reply.activated && !chosen) size_.Choose(percent);
        x += w + kGap;
    }
    return h;
}

} // namespace infinity::ui
