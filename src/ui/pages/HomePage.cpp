#include "ui/pages/HomePage.h"

#include <ctime>
#include <format>
#include <string>
#include <vector>

#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

namespace {

std::string Str(std::string_view s) { return std::string(s); }

// The local time as HH:MM (libc++ has no time zones in <chrono> yet).
std::string ClockText() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    return std::format("{:02}:{:02}", local.tm_hour, local.tm_min);
}

} // namespace

HomePage::HomePage(INavigator &navigator, IAppControl &app, core::identity::ISignIn &signin, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), signin_(signin), text_(text) {}

void HomePage::Frame(kit::Ui &ui) {
    // signed out (here, or in a game sharing the account): back to the welcome page
    if (signin_.Snapshot().phase == core::identity::SignInSnapshot::Phase::SignedOut) {
        navigator_.Reset("signin");
        return;
    }
    TopBar(ui);
    Library(ui, ui.theme.m.top_bar + 60);
    Dock(ui, ui.H() - ui.theme.m.hint_bar - ui.theme.m.dock_button - 2 * ui.theme.m.dock_pad_y - 40);
    ui.HintBar({{kit::Pad::Accept, Str(text_.Get("hint.select"))}, {kit::Pad::Y, Str(text_.Get("home.friends"))}});
    if (ui.Pressed(kit::Pad::Y)) ComingSoon(ui, text_.Get("home.friends"));
}

void HomePage::TopBar(kit::Ui &ui) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float m = ui.theme.m.margin;
    const float cy = ui.theme.m.top_bar / 2;
    ui.Text(kit::Weight::ExtraBold, type.display, m, cy - type.display * kit::kLine / 2, pal.text, Str(text_.Get("app.name")));
    const std::string clock = ClockText();
    const float w = ui.TextWidth(kit::Weight::SemiBold, type.heading, clock);
    ui.Text(kit::Weight::SemiBold, type.heading, ui.W() - m - w, cy - type.heading * kit::kLine / 2, pal.text, clock);
    Account(ui, ui.W() - m - w - 48, cy);
}

// The account chip: the gamertag with its disc; A opens what can be done with it (sign out).
void HomePage::Account(kit::Ui &ui, float x1, float cy) {
    const auto &pal = ui.theme.pal;
    const std::string name = signin_.Snapshot().name;
    const float em = ui.theme.type.row, disc = 56, pad = 14;
    const float w = pad + disc + 16 + ui.TextWidth(kit::Weight::SemiBold, em, name) + 24;
    const kit::Rect r{x1 - w, cy - disc / 2 - pad, x1, cy + disc / 2 + pad};
    const kit::Reply reply = ui.Stop("home.account", r);
    if (reply.focused) ui.FocusRing(r.x0, r.y0, r.x1, r.y1, 40, pal.focus_fill);
    ui.HoverFill("home.account", r.x0, r.y0, r.x1, r.y1, 40);
    kit::Art art;
    art.avatar = true;
    art.name = name;
    ui.DrawArt(art, r.x0 + pad, cy - disc / 2, disc);
    ui.Text(kit::Weight::SemiBold, em, r.x0 + pad + disc + 16, cy - em * kit::kLine / 2, pal.text, name);
    if (reply.activated) {
        kit::ModalSpec modal;
        modal.id = "home.account.modal";
        std::string title = Str(text_.Get("account.signed_in_as"));
        if (const auto at = title.find("{name}"); at != std::string::npos) title.replace(at, 6, name);
        modal.title = title;
        modal.body = Str(text_.Get("account.body"));
        kit::ModalAction sign_out;
        sign_out.label = Str(text_.Get("account.sign_out"));
        sign_out.kind = kit::ButtonKind::Danger;
        modal.actions = {sign_out};
        modal.bottom = Str(text_.Get("common.cancel"));
        ui.OpenModal(modal);
    }
    const kit::ModalResult result = ui.PollModal("home.account.modal");
    if (result.state == kit::ModalResult::Action && result.index == 0) signin_.SignOut();
}

void HomePage::Library(kit::Ui &ui, float top) {
    const auto &pal = ui.theme.pal;
    const float m = ui.theme.m.margin;
    ui.Text(kit::Weight::Regular, 36, m + 4, top - 70, pal.accent, Str(text_.Get("home.your_games")));

    ui.BeginGroup("home.library");
    kit::TileSpec add;
    add.id = "home.add_game";
    add.title = Str(text_.Get("home.add_game"));
    add.subtitle = Str(text_.Get("home.add_game.subtitle"));
    add.icon = "plus";
    add.seed = "#2";
    add.is_default = true;
    if (ui.Tile(add, m, top).activated) ComingSoon(ui, add.title);
    ui.EndGroup();
}

void HomePage::Dock(kit::Ui &ui, float y) {
    std::vector<kit::DockSpec> buttons(4);
    buttons[0].id = "dock.friends", buttons[0].icon = "friends", buttons[0].label = Str(text_.Get("home.friends"));
    buttons[1].id = "dock.settings", buttons[1].icon = "settings", buttons[1].label = Str(text_.Get("home.settings"));
    buttons[2].id = "dock.fullscreen", buttons[2].icon = app_.IsFullscreen() ? "window" : "fullscreen";
    buttons[2].label = Str(text_.Get(app_.IsFullscreen() ? "home.window" : "home.fullscreen"));
    buttons[2].tint = kit::kTintFullscreen;
    buttons[3].id = "dock.quit", buttons[3].icon = "exit", buttons[3].label = Str(text_.Get("home.quit")), buttons[3].tint = kit::kTintQuit;

    switch (ui.Dock("home.dock", buttons, ui.W() / 2, y)) {
    case 0: ComingSoon(ui, buttons[0].label); break;
    case 1: ComingSoon(ui, buttons[1].label); break;
    case 2: app_.ToggleFullscreen(); break;
    case 3: app_.RequestQuit(); break;
    default: break;
    }
}

void HomePage::ComingSoon(kit::Ui &ui, std::string_view what) {
    kit::ToastSpec toast;
    toast.title = std::string(what);
    toast.body = Str(text_.Get("common.coming_soon"));
    toast.icon = "info";
    ui.Toast(toast);
    (void)navigator_;
}

} // namespace infinity::ui
