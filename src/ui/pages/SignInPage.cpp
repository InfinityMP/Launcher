#include "ui/pages/SignInPage.h"

#include <algorithm>
#include <vector>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"
#include "ui/pages/welcome/IntroStep.h"
#include "ui/pages/welcome/LanguageStep.h"
#include "ui/pages/welcome/LooksStep.h"

namespace infinity::ui {

namespace {

constexpr float kStepsY = 86;  // the steps' discs, centred on it
constexpr float kDisc = 22;

size_t At(WelcomeStep step) { return static_cast<size_t>(step); }

} // namespace

SignInPage::SignInPage(core::identity::ISignIn &signin, INavigator &navigator, IAppControl &app, IBrandArt &brand, core::online::IEndpoints &endpoints,
                       WelcomeChoices choices, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), brand_(brand), text_(text), flow_(choices.first_run) {
    auto discord = std::make_unique<DiscordStep>(signin, app, endpoints, text);
    discord_ = discord.get();
    steps_[At(WelcomeStep::Welcome)] = std::make_unique<IntroStep>(brand, text);
    steps_[At(WelcomeStep::Language)] = std::make_unique<LanguageStep>(choices.languages, text);
    steps_[At(WelcomeStep::Looks)] = std::make_unique<LooksStep>(choices.appearance, choices.size, text);
    steps_[At(WelcomeStep::Discord)] = std::move(discord);
}

bool SignInPage::OnBack() {
    if (Current().Busy()) Current().Cancel();
    else flow_.Back();
    return true; // nothing under this page: Back never leaves it
}

void SignInPage::Frame(kit::Ui &ui) {
    if (discord_->Poll()) {
        if (!left_) navigator_.Reset("home"), left_ = true;
        return;
    }
    if (flow_.Index() != shown_) shown_ = flow_.Index(), shown_at_ = ui.Now();

    const auto &m = ui.theme.m;
    if (flow_.Step() != WelcomeStep::Welcome) Brand(ui, kStepsY);
    Steps(ui, kStepsY);

    const float cx = ui.W() / 2, half = std::min(560.0f, cx - m.margin - 40);
    const float x0 = cx - half, x1 = cx + half;
    const float footer = ui.H() - m.hint_bar - 32 - m.button_height;
    const float top = kStepsY + 84, bottom = footer - 24;

    // the step, fading in when it is new
    IWelcomeStep &step = Current();
    const float t = std::clamp(static_cast<float>(ui.Now() - shown_at_) / ui.theme.motion.page_fade, 0.0f, 1.0f);
    const float alpha = ui.SetAlpha(1 - (1 - t) * (1 - t) * (1 - t));
    kit::ScrollSpec scroll;
    scroll.fade = 40;
    const float off = ui.BeginScroll("welcome.step." + std::to_string(shown_), kit::Rect{x0 - 40, top, x1 + 40, bottom}, scroll);
    const float h = step.Frame(ui, x0, top + 16 - off, x1, bottom - top - 32);
    ui.EndScroll(h + 32);
    ui.SetAlpha(alpha);

    Footer(ui, x0, footer, x1);

    std::vector<kit::Hint> hints;
    if (step.Busy()) hints.push_back({kit::Pad::Back, Fill(text_, "hint.cancel")});
    else if (flow_.Step() != WelcomeStep::Welcome) hints.push_back({kit::Pad::Back, Fill(text_, "hint.back")});
    hints.push_back({kit::Pad::Accept, Fill(text_, "hint.select")});
    ui.HintBar(hints);
}

void SignInPage::Brand(kit::Ui &ui, float cy) {
    const float x = ui.theme.m.margin, size = 56, em = 36;
    float tx = x;
    if (const Picture logo = brand_.Logo()) {
        ui.Image(logo.id, logo.w, logo.h, x, cy - size / 2, x + size, cy + size / 2);
        tx = x + size + 10;
    }
    ui.Text(kit::Weight::ExtraBold, em, tx, cy - em * kit::kLine / 2, ui.theme.pal.text, Fill(text_, "app.name"));
}

void SignInPage::Steps(kit::Ui &ui, float cy) {
    const auto &pal = ui.theme.pal;
    const float em = ui.theme.type.caption, number_em = 22;
    const float spacing = std::min(260.0f, (ui.W() - 2 * ui.theme.m.margin) / WelcomeFlow::kSteps);
    const float first = ui.W() / 2 - spacing * (WelcomeFlow::kSteps - 1) / 2;
    const int now = flow_.Index();
    for (int i = 0; i < WelcomeFlow::kSteps; ++i) {
        const float x = first + static_cast<float>(i) * spacing;
        if (i > 0) ui.RectFill(x - spacing + kDisc + 12, cy - 1.5f, x - kDisc - 12, cy + 1.5f, i <= now ? pal.good : pal.track, 1.5f);
        if (i < now) {
            ui.Disc(x, cy, kDisc, pal.good);
            ui.Icon("check", x - 12, cy - 12, 24, pal.on_accent, 3.0f);
        } else {
            if (i == now) {
                ui.Disc(x, cy, kDisc, pal.accent);
            } else {
                ui.Disc(x, cy, kDisc, pal.track);
                ui.Disc(x, cy, kDisc - 3, pal.background);
            }
            const std::string number = std::to_string(i + 1);
            const float nw = ui.TextWidth(kit::Weight::Bold, number_em, number);
            ui.Text(kit::Weight::Bold, number_em, x - nw / 2, cy - number_em * kit::kLine / 2, i == now ? pal.on_accent : pal.text_muted, number);
        }
        const std::string name = steps_[static_cast<size_t>(i)]->Name();
        const kit::Weight weight = i == now ? kit::Weight::SemiBold : kit::Weight::Regular;
        const float max = spacing - 24, w = std::min(max, ui.TextWidth(weight, em, name));
        ui.TextFit(weight, em, x - w / 2, cy + kDisc + 12, i == now ? pal.text : pal.text_muted, name, max);
    }
}

void SignInPage::Footer(kit::Ui &ui, float x0, float y, float x1) {
    IWelcomeStep &step = Current();
    if (step.Busy()) return; // the sign-in under way has its own Cancel
    // each step's own ids: the focus starts on the new step's choice, not on the button pressed
    const std::string index = std::to_string(flow_.Index());
    const bool first = flow_.Step() == WelcomeStep::Welcome;
    if (!first) {
        kit::ButtonSpec back;
        back.id = "welcome.back." + index;
        back.label = Fill(text_, "hint.back");
        back.icon = "chevronLeft";
        back.min_width = 220;
        if (ui.Button(back, x0, y).activated) flow_.Back();
    }
    const std::string label = step.NextLabel();
    if (label.empty()) return;
    kit::ButtonSpec next;
    next.id = "welcome.next." + index;
    next.label = label;
    next.kind = kit::ButtonKind::Primary;
    next.is_default = first;
    next.min_width = first ? 420 : 280;
    const float w = ui.ButtonWidth(next);
    if (ui.Button(next, first ? (x0 + x1 - w) / 2 : x1 - w, y).activated) flow_.Next();
}

} // namespace infinity::ui
