#include "ui/pages/welcome/LanguageStep.h"

#include <algorithm>

#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

constexpr float kCardH = 84, kGap = 20, kPad = 28;

} // namespace

std::string LanguageStep::Name() const { return Fill(text_, "launcher.settings.language"); }

std::string LanguageStep::NextLabel() const { return Fill(text_, "signin.continue"); }

float LanguageStep::Frame(kit::Ui &ui, float x0, float y, float x1, float) {
    const float top = y;
    y += welcome::Heading(ui, Fill(text_, "welcome.language.title"), Fill(text_, "launcher.settings.language.caption"), x0, y, x1) + 40;

    const std::string system = Fill(text_, "launcher.settings.language.system", {{"language", languages_.SystemName()}});
    Card(ui, "", system, "computer", kit::Rect{x0, y, x1, y + kCardH});
    y += kCardH + kGap;

    // four across a wide column, three in a narrow one
    const int cols = x1 - x0 >= 1000 ? 4 : 3;
    const float w = (x1 - x0 - kGap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    const std::vector<LanguageOption> options = languages_.Options();
    for (size_t i = 0; i < options.size(); ++i) {
        const float cx = x0 + static_cast<float>(static_cast<int>(i) % cols) * (w + kGap);
        const float cy = y + static_cast<float>(static_cast<int>(i) / cols) * (kCardH + kGap);
        Card(ui, options[i].code, options[i].name, nullptr, kit::Rect{cx, cy, cx + w, cy + kCardH});
    }
    const int rows = (static_cast<int>(options.size()) + cols - 1) / cols;
    y += static_cast<float>(rows) * (kCardH + kGap) - kGap;
    return y - top;
}

void LanguageStep::Card(kit::Ui &ui, const std::string &code, const std::string &name, const char *icon, const kit::Rect &r) {
    const auto &pal = ui.theme.pal;
    const bool chosen = languages_.Chosen() == code;
    const kit::Reply reply = welcome::ChoiceCard(ui, code.empty() ? "welcome.language.system" : "welcome.language." + code, r, chosen);
    const float em = 30, cy = (r.y0 + r.y1) / 2;
    float x = r.x0 + kPad;
    if (icon) {
        ui.Icon(icon, x, cy - 18, 36, chosen ? pal.accent : pal.text_muted, 2.2f);
        x += 36 + 18;
    }
    ui.TextFit(chosen ? kit::Weight::Bold : kit::Weight::SemiBold, em, x, cy - em * kit::kLine / 2, pal.text, name, r.x1 - x - kPad - 40);
    if (chosen) welcome::ChosenTick(ui, r.x1 - kPad - 8, cy);
    if (reply.activated && !chosen) languages_.Choose(code);
}

} // namespace infinity::ui
