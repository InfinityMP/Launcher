#include "ui/pages/HomePage.h"

#include <algorithm>
#include <ctime>
#include <format>
#include <string>
#include <vector>

#include "core/online/Links.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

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

HomePage::HomePage(INavigator &navigator, IAppControl &app, core::identity::ISignIn &signin, core::games::IGameService &games,
                   IGameArt &art, ShellServices shell, GameSelection &selection, core::identity::IFriends &friends,
                   const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), signin_(signin), games_(games), art_(art), shell_(shell), selection_(selection), friends_(friends, shell.pictures, text),
      text_(text) {
    friends_.open_profile = [this](const std::string &player) { OpenProfile(player); };
}

void HomePage::Frame(kit::Ui &ui) {
    // signed out (here, or in a game sharing the account): back to the welcome page
    if (signin_.Snapshot().phase == core::identity::SignInSnapshot::Phase::SignedOut) {
        navigator_.Reset("signin");
        return;
    }
    // a game Recomp Launcher had: on Home now, to be set up for online play from its page
    for (const std::string &id : games_.TakeAdopted())
        if (const core::games::GameDescriptor *game = games_.Catalog().Find(id)) {
            kit::ToastSpec found;
            found.id = "home.adopted." + id;
            found.title = Fill(text_, "home.adopted.title", {{"game", game->Name()}});
            found.body = Fill(text_, "home.adopted.body");
            found.icon = "download";
            found.stay_ms = 9000;
            ui.Toast(found);
        }
    // the privacy policy, once a session, when the provider asks for the consent (the games' online needs it)
    if (shell_.consent.Consent().phase == core::identity::ConsentSnapshot::Phase::Needed && !privacy_offered_) {
        privacy_offered_ = true;
        navigator_.Push("privacy");
    }
    TopBar(ui);
    Library(ui, ui.theme.m.top_bar + 60);
    Dock(ui, ui.H() - ui.theme.m.hint_bar - ui.DockHeight() - 24); // the focused button's label clear of the hint bar
    // Friends: a sidebar over the page, opened from its hint (Y), never open by itself
    if (show_friends_) {
        show_friends_ = friends_.Frame(ui);
        ui.HintBar({{kit::Pad::Back, Str(text_.Get("hint.close"))}, {kit::Pad::Y, Str(text_.Get("home.friends"))}});
    } else {
        ui.HintBar({{kit::Pad::Accept, Str(text_.Get("hint.select"))}, {kit::Pad::Y, Str(text_.Get("home.friends"))}});
        if (ui.Pressed(kit::Pad::Y)) show_friends_ = true;
    }
}

void HomePage::TopBar(kit::Ui &ui) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float m = ui.theme.m.margin;
    const float cy = ui.theme.m.top_bar / 2;
    // the Infinity logo, and the name beside it in capitals
    float x = m;
    if (const Picture logo = shell_.brand.Logo()) {
        const float size = 76;
        ui.Image(logo.id, logo.w, logo.h, x, cy - size / 2, x + size, cy + size / 2);
        x += size + 18;
    }
    std::string name = Str(text_.Get("app.name"));
    for (char &c : name)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    ui.Text(kit::Weight::ExtraBold, type.display, x, cy - type.display * kit::kLine / 2, pal.text, name);
    const float links = Links(ui, ui.W() - m, cy) - 36;
    const std::string clock = ClockText();
    const float w = ui.TextWidth(kit::Weight::SemiBold, type.heading, clock);
    ui.Text(kit::Weight::SemiBold, type.heading, links - w, cy - type.heading * kit::kLine / 2, pal.text, clock);
    float left = Device(ui, links - w - 36, cy) - 28;
    // a community service in the place of an official one: marked, its tip saying which
    std::string community;
    for (const std::string &url : {shell_.endpoints.Identity(), shell_.endpoints.Beholder()})
        if (!core::online::IsOfficialIdentity(url) && !core::online::IsOfficialBeholder(url)) community += (community.empty() ? "" : ", ") + url;
    if (!community.empty())
        left -= ui.AlertBadge("home.community", Fill(text_, "launcher.settings.community"), Fill(text_, "launcher.settings.community.tip", {{"service", community}}),
                              left, cy).w + 24;
    left = Update(ui, left, cy);
    Account(ui, left - 8, cy);
}

// Where the community is, in the top right corner: Discord and GitHub, each in its own colour while in focus.
float HomePage::Links(kit::Ui &ui, float x1, float cy) {
    const auto &pal = ui.theme.pal;
    struct Link {
        const char *id, *icon, *tip;
        std::string_view url;
        uint32_t brand;
    };
    const Link links[] = {{"home.github", "brand.github", "launcher.settings.about.github", core::online::kGitHub, 0xFF24292F},
                          {"home.discord", "brand.discord", "launcher.settings.about.discord", core::online::kDiscordInvite, 0xFF5865F2}};
    const float d = 66;
    float x = x1;
    for (const Link &l : links) {
        x -= d;
        const kit::Rect r{x, cy - d / 2, x + d, cy + d / 2};
        const kit::Reply reply = ui.Stop(l.id, r);
        const bool lit = reply.focused || reply.hovered;
        if (reply.focused) ui.FocusRing(r.x0 - 7, r.y0 - 7, r.x1 + 7, r.y1 + 7, d / 2 + 7, 0, ui.theme.m.ring);
        const uint32_t fill = lit ? l.brand : pal.surface_alt;
        ui.Disc(x + d / 2, cy, d / 2, fill);
        ui.IconFill(l.icon, x + (d - 34) / 2, cy - 17, 34, lit ? 0xFFFFFFFF : pal.text, fill);
        if (lit) ui.ShowTip(Fill(text_, l.tip), r);
        if (reply.activated) app_.OpenUrl(std::string(l.url));
        x -= 14;
    }
    return x + 14;
}

float HomePage::Device(kit::Ui &ui, float x1, float cy) {
    using core::system::BatteryStatus;
    using core::system::NetworkStatus;
    const auto &pal = ui.theme.pal;
    const DeviceSnapshot d = shell_.device.Snapshot();
    float x = x1;
    // the network: Wi-Fi's bars over the faint full fan, a cable, or the fan struck through
    const float icon = 42;
    x -= icon;
    if (d.network.kind == NetworkStatus::Kind::Wifi) {
        ui.Icon("signal", x, cy - icon / 2, icon, pal.text_faint, 2.2f);
        static constexpr const char *kBars[] = {"signal0", "signal1", "signal2", "signal"};
        ui.Icon(kBars[std::clamp(d.network.bars, 0, 3)], x, cy - icon / 2, icon, pal.text, 2.2f);
    } else if (d.network.kind == NetworkStatus::Kind::Wired) {
        ui.Icon("ethernet", x, cy - icon / 2, icon, pal.text, 2.0f);
    } else {
        ui.Icon("signalOff", x, cy - icon / 2, icon, pal.text_muted, 2.2f);
    }
    if (!d.battery) return x; // a desktop
    // the battery: its body filled to its charge (red at 20% and below), the nub at its right, the percent before it
    const BatteryStatus &b = *d.battery;
    const float bw = 50, bh = 26, nub = 5;
    x -= 28 + nub + bw;
    const kit::Rect body{x, cy - bh / 2, x + bw, cy + bh / 2};
    ui.RectLine(body.x0, body.y0, body.x1, body.y1, pal.text, 6, 2.5f);
    ui.RectFill(body.x1 + 1, cy - 6, body.x1 + nub, cy + 6, pal.text, 2);
    const uint32_t fill = b.source != BatteryStatus::Source::OnBattery ? pal.good : b.percent <= 20 ? pal.bad : pal.text;
    const float inner = (bw - 10) * static_cast<float>(std::clamp(b.percent, 0, 100)) / 100;
    if (inner > 0) ui.RectFill(body.x0 + 5, body.y0 + 5, body.x0 + 5 + inner, body.y1 - 5, fill, 3);
    if (b.source != BatteryStatus::Source::OnBattery) { // the charger in
        x -= 34;
        ui.Icon("plug", x, cy - 15, 30, pal.good, 2.0f);
    }
    const float em = ui.theme.type.caption;
    const std::string percent = std::to_string(b.percent) + "%";
    x -= ui.TextWidth(kit::Weight::SemiBold, em, percent) + 10;
    ui.Text(kit::Weight::SemiBold, em, x, cy - em * kit::kLine / 2, pal.text, percent);
    return x;
}

// The account chip: the gamertag with its disc; A opens what can be done with it (sign out).
// The launcher's update beside the account: offered (its notes asked about), coming down, or in place. Once in
// place the launcher starts again by itself, unless a game or a setup runs (then the badge waits for the player).
float HomePage::Update(kit::Ui &ui, float x1, float cy) {
    using Phase = core::update::UpdateSnapshot::Phase;
    const core::update::UpdateSnapshot u = shell_.updates.Snapshot();
    const auto setup = games_.Setup().phase;
    const auto play = games_.Playing().phase;
    const bool busy = setup == core::games::SetupSnapshot::Phase::Running || play == core::games::PlaySnapshot::Phase::Preparing ||
                      play == core::games::PlaySnapshot::Phase::Running;
    if (u.phase == Phase::Ready && !busy) {
        app_.RequestRestart();
        return x1;
    }
    kit::Ui::BadgeSpec b;
    b.id = "home.update";
    switch (u.phase) {
    case Phase::Available:
        b.icon = "download", b.text = Fill(text_, "home.update.available", {{"version", u.version}});
        break;
    case Phase::Downloading:
        b.busy = true, b.progress = static_cast<float>(u.progress);
        b.text = Fill(text_, "home.update.downloading", {{"percent", std::to_string(static_cast<int>(u.progress * 100))}});
        break;
    case Phase::Ready:
        b.icon = "refresh", b.text = Fill(text_, "home.update.ready");
        b.tip = Fill(text_, "home.update.ready.tip");
        break;
    case Phase::Failed:
        b.icon = "warning", b.colour = ui.theme.pal.warn, b.text = Fill(text_, "home.update.failed");
        b.tip = u.error;
        break;
    default:
        return x1;
    }
    const kit::Reply r = ui.Badge(b, x1, cy);
    if (r.activated) {
        if (u.phase == Phase::Ready) {
            app_.RequestRestart();
        } else if (u.phase == Phase::Available || u.phase == Phase::Failed) {
            kit::ModalSpec modal;
            modal.id = "home.update.modal";
            modal.title = Fill(text_, "home.update.title", {{"version", u.version}});
            modal.body = u.phase == Phase::Failed ? u.error : (u.notes.empty() ? Fill(text_, "home.update.body") : u.notes);
            kit::ModalAction install;
            install.label = Fill(text_, "home.update.install");
            install.kind = kit::ButtonKind::Primary;
            modal.actions = {install};
            modal.bottom = Fill(text_, "common.cancel");
            ui.OpenModal(modal);
        }
    }
    if (const auto m = ui.PollModal("home.update.modal"); m.state == kit::ModalResult::Action && m.index == 0) shell_.updates.Install();
    return x1 - r.w - 20;
}

void HomePage::Account(kit::Ui &ui, float x1, float cy) {
    const auto &pal = ui.theme.pal;
    const auto me = signin_.Snapshot();
    const std::string &name = me.name;
    const float em = ui.theme.type.row, disc = 56, pad = 14;
    const float w = pad + disc + 16 + ui.TextWidth(kit::Weight::SemiBold, em, name) + 24;
    const kit::Rect r{x1 - w, cy - disc / 2 - pad, x1, cy + disc / 2 + pad};
    const kit::Reply reply = ui.Stop("home.account", r);
    if (reply.focused) ui.FocusRing(r.x0, r.y0, r.x1, r.y1, 40, pal.focus_fill);
    ui.HoverFill("home.account", r.x0, r.y0, r.x1, r.y1, 40);
    kit::Art art;
    art.avatar = true;
    art.name = name;
    art.image = shell_.pictures.Avatar(me.avatar_url.empty() ? friends_.MyAvatarUrl() : me.avatar_url).id;
    ui.DrawArt(art, r.x0 + pad, cy - disc / 2, disc);
    ui.Text(kit::Weight::SemiBold, em, r.x0 + pad + disc + 16, cy - em * kit::kLine / 2, pal.text, name);
    if (reply.activated) {
        kit::ModalSpec modal;
        modal.id = "home.account.modal";
        std::string title = Str(text_.Get("account.signed_in_as"));
        if (const auto at = title.find("{name}"); at != std::string::npos) title.replace(at, 6, name);
        modal.title = title;
        modal.body = Str(text_.Get("account.body"));
        kit::ModalAction profile;
        profile.label = Fill(text_, "profile.view");
        profile.kind = kit::ButtonKind::Primary;
        kit::ModalAction sign_out;
        sign_out.label = Str(text_.Get("account.sign_out"));
        sign_out.kind = kit::ButtonKind::Danger;
        modal.actions = {profile, sign_out};
        modal.bottom = Str(text_.Get("common.cancel"));
        ui.OpenModal(modal);
    }
    const kit::ModalResult result = ui.PollModal("home.account.modal");
    if (result.state == kit::ModalResult::Action && result.index == 0) OpenProfile("");
    if (result.state == kit::ModalResult::Action && result.index == 1) signin_.SignOut();
}

void HomePage::OpenProfile(const std::string &player) {
    selection_.player = player;
    navigator_.Push("profile");
}

void HomePage::Library(kit::Ui &ui, float top) {
    const auto &pal = ui.theme.pal;
    const float m = ui.theme.m.margin;
    ui.Text(kit::Weight::Regular, 36, m + 4, top - 70, pal.accent, Str(text_.Get("home.your_games")));

    // a setup that finished changes what the tiles say
    const auto setup = games_.Setup();
    if (setup.revision != seen_setup_ && setup.phase != core::games::SetupSnapshot::Phase::Running) {
        seen_setup_ = setup.revision;
        games_.Refresh();
    }
    const auto playing = games_.Playing();
    const bool busy_play = playing.phase == core::games::PlaySnapshot::Phase::Running ||
                           playing.phase == core::games::PlaySnapshot::Phase::Preparing;

    const core::online::OnlineSnapshot online = shell_.online.Snapshot();
    ui.BeginGroup("home.library");
    float x = m;
    const float step = ui.theme.m.tile + ui.theme.m.tile_gap;
    for (const core::games::LibraryGame &g : games_.Games()) {
        const std::string &id = g.entry.game_id;
        kit::TileSpec tile;
        tile.id = "home.game." + id;
        tile.title = g.facts.game->Name();
        tile.seed = g.facts.game->infinity.tile_seed;
        tile.icon = "play";
        // the art carries the game's logo: no title written over it
        if (const Picture pic = art_.Get(id, ArtKind::Square)) tile.image = pic.id, tile.image_w = pic.w, tile.image_h = pic.h, tile.title.clear();
        const bool setting_up = setup.phase == core::games::SetupSnapshot::Phase::Running && games_.SetupGame() == id;
        if (setting_up) {
            tile.subtitle = Str(text_.Get("home.tile.setting_up"));
            tile.progress = static_cast<float>(setup.overall);
        } else if (busy_play && playing.game_id == id) {
            tile.subtitle = Str(text_.Get("home.tile.playing"));
        } else {
            tile.subtitle = Str(text_.Get(g.ReadyToPlay() ? "home.tile.ready" : "home.tile.needs_setup"));
            tile.alert = !g.ReadyToPlay();
        }
        if (g.entry.origin == core::games::LibraryEntry::Origin::RecompLauncher) tile.footer = Str(text_.Get("home.tile.from_rl"));
        // how many play it now, on every server (the network's status)
        if (const auto it = online.games.find(g.facts.game->infinity.server_game); online.known && it != online.games.end())
            tile.badge = Fill(text_, "home.tile.online", {{"count", std::to_string(it->second.players)}});
        tile.is_default = x == m;
        if (ui.Tile(tile, x, top).activated) {
            selection_.game_id = id;
            navigator_.Push("game");
        }
        x += step;
    }
    kit::TileSpec add;
    add.id = "home.add_game";
    add.title = Str(text_.Get("home.add_game"));
    add.subtitle = Str(text_.Get("home.add_game.subtitle"));
    add.icon = "plus";
    add.seed = "#2";
    add.is_default = games_.Games().empty();
    // every game is on Home already: nothing left to add
    if (games_.Games().size() < games_.Catalog().All().size() && ui.Tile(add, x, top).activated) navigator_.Push("addgame");
    ui.EndGroup();
}
void HomePage::Dock(kit::Ui &ui, float y) {
    std::vector<kit::DockSpec> buttons(3);
    buttons[0].id = "dock.settings", buttons[0].icon = "settings", buttons[0].label = Str(text_.Get("home.settings"));
    buttons[1].id = "dock.fullscreen", buttons[1].icon = app_.IsFullscreen() ? "window" : "fullscreen";
    buttons[1].label = Str(text_.Get(app_.IsFullscreen() ? "home.window" : "home.fullscreen"));
    buttons[1].tint = kit::kTintFullscreen;
    buttons[2].id = "dock.quit", buttons[2].icon = "exit", buttons[2].label = Str(text_.Get("home.quit")), buttons[2].tint = kit::kTintQuit;

    switch (ui.Dock("home.dock", buttons, ui.W() / 2, y)) {
    case 0: navigator_.Push("settings"); break;
    case 1: app_.ToggleFullscreen(); break;
    case 2: app_.RequestQuit(); break;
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
