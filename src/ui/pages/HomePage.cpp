#include "ui/pages/HomePage.h"

#include <algorithm>
#include <ctime>
#include <format>
#include <string>
#include <vector>

#include "core/online/Links.h"
#include "core/platform/Candidate.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/ExtrasView.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

constexpr float kGrow = 1.1f; // the focused game's tile, against the others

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
                   IHomeLayout &layout, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), signin_(signin), games_(games), art_(art), shell_(shell), selection_(selection),
      new_game_(navigator, games, shell.new_games, shell.game_texts, art, selection, text), friends_(friends, shell.pictures, text),
      account_(signin, text), layout_(layout), text_(text) {
    friends_.open_profile = [this](const std::string &player) { OpenProfile(player); };
    friends_.can_join = [this](const core::identity::FriendEntry &f) { return GameOf(f) && !Busy(); };
    friends_.join = [this](const core::identity::FriendEntry &f) { JoinFriend(f); };
    friends_.name_of = [this](const std::string &game) {
        for (const auto &g : games_.Catalog().All())
            if (g.infinity.server_game == game) return g.Name();
        return std::string();
    };
    friends_.texts_of = [this](const std::string &game) -> std::shared_ptr<const core::i18n::ITextCatalog> {
        for (const core::games::LibraryGame &g : games_.Games())
            if (g.facts.game && g.facts.game->infinity.server_game == game) return shell_.game_texts.OverEnglish(g.entry.game_id);
        return nullptr;
    };
    friends_.can_answer = [this](const core::identity::Invitation &inv) { return GameOf(inv) && !Busy(); };
    friends_.answer = [this](const core::identity::Invitation &inv) { Answer(inv); };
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
    Invitations(ui);
    TopBar(ui);
    const float dock = ui.H() - ui.theme.m.hint_bar - ui.DockHeight() - 24; // the focused button's label clear of the hint bar
    Library(ui, ui.theme.m.top_bar + 60, dock - 24);
    Dock(ui, dock);
    Announce(ui);
    if (new_game_.IsOpen()) { // over the page, until it is answered
        new_game_.Frame(ui);
        return;
    }
    // Friends: a sidebar over the page, opened from its hint (Y), never open by itself
    if (show_friends_) {
        show_friends_ = friends_.Frame(ui);
        ui.HintBar({{kit::Pad::Back, Str(text_.Get("hint.close"))}, {kit::Pad::Y, Str(text_.Get("home.friends"))}});
    } else {
        ui.HintBar({{kit::Pad::Accept, Str(text_.Get("hint.select"))}, {kit::Pad::Y, Str(text_.Get("home.friends"))}});
        if (ui.Pressed(kit::Pad::Y)) {
            show_friends_ = true;
            PutCardsAway(); // the sidebar lists them, under where they are
        }
    }
}

bool HomePage::Busy() const {
    const auto setup = games_.Setup().phase;
    const auto play = games_.Playing().phase;
    return setup == core::games::SetupSnapshot::Phase::Running || play == core::games::PlaySnapshot::Phase::Preparing ||
           play == core::games::PlaySnapshot::Phase::Running;
}

void HomePage::Announce(kit::Ui &ui) {
    if (!since_) since_ = ui.Now();
    if (ui.Now() < since_ + 600 || new_game_.IsOpen() || show_friends_ || ui.AnyModal() || Busy()) return; // Home settles first
    new_game_.Offer(ui);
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
    const float links = layout_.Switchable() ? Mode(ui, ui.W() - m, cy) - 36 : ui.W() - m;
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
    if (core::platform::Candidate())
        left -= ui.AlertBadge("home.candidate", Fill(text_, "game.versions.pre"), "Infinity Launcher " + shell_.updates.Current(), left, cy).w + 24;
    left = Update(ui, left, cy);
    Account(ui, left - 8, cy);
}

// The layout of the games, in the top right corner: big screen (a row of tiles) or desktop (a grid of box art). The
// button shows the one it switches to; the choice is kept.
float HomePage::Mode(kit::Ui &ui, float x1, float cy) {
    const auto &pal = ui.theme.pal;
    const float d = 66, x = x1 - d;
    const kit::Rect r{x, cy - d / 2, x1, cy + d / 2};
    const kit::Reply reply = ui.Stop("home.mode", r);
    const bool lit = reply.focused || reply.hovered;
    if (reply.focused) ui.FocusRing(r.x0 - 7, r.y0 - 7, r.x1 + 7, r.y1 + 7, d / 2 + 7, 0, ui.theme.m.ring);
    const uint32_t fill = lit ? pal.accent : pal.surface_alt;
    ui.Disc(x + d / 2, cy, d / 2, fill);
    ui.Icon(layout_.Desktop() ? "gamepad" : "monitor", x + (d - 36) / 2, cy - 18, 36, lit ? cards::OnColour(fill) : pal.text, 2.2f);
    if (lit) ui.ShowTip(Fill(text_, layout_.Desktop() ? "home.mode.bigscreen" : "home.mode.desktop"), r);
    if (reply.activated) layout_.Switch();
    return x;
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
    const bool busy = Busy();
    if (u.phase == Phase::Ready && !busy) {
        app_.RequestRestart();
        return x1;
    }
    kit::Ui::BadgeSpec b;
    b.id = "home.update";
    Offer(ui, u);
    if (!busy) TakeLibrary(ui);
    switch (u.phase) { // a newer version out: the offer and the bell's dot say it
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
        if (u.phase == Phase::Ready) app_.RequestRestart();
        else navigator_.Push("whatsnew"); // a failure: what's new says it, and tries again
    }
    return x1 - r.w - 20;
}

// A newer version out: asked once, as the launcher starts or when it is found: update now, or not now (then the
// bell's dot and its page's banner keep it at hand).
void HomePage::Offer(kit::Ui &ui, const core::update::UpdateSnapshot &u) {
    using Phase = core::update::UpdateSnapshot::Phase;
    if (u.phase == Phase::Available && !u.dismissed && offered_ != u.version && !ui.AnyModal() && !new_game_.IsOpen()) {
        offered_ = u.version;
        kit::ModalSpec modal;
        modal.id = "home.update.offer";
        modal.title = Fill(text_, "whatsnew.update.available", {{"version", u.version}});
        modal.body = Fill(text_, "whatsnew.update.body", {{"current", shell_.updates.Current()}});
        kit::ModalAction install;
        install.label = Fill(text_, "home.update.install");
        install.kind = kit::ButtonKind::Primary;
        modal.actions = {install};
        modal.bottom = Fill(text_, "whatsnew.update.later");
        ui.OpenModal(modal);
    }
    const auto m = ui.PollModal("home.update.offer");
    if (m.state == kit::ModalResult::Action && m.index == 0) shell_.updates.Install();
    else if (m.state == kit::ModalResult::Dismissed) shell_.updates.Dismiss();
}

// Other games came while the launcher runs: put in place at once, without a restart, the next time Home is idle (no game, setup
// or download running, nothing open over it). Home opens again with them, and announces what is new.
void HomePage::TakeLibrary(kit::Ui &ui) {
    if (shell_.library.Others() && !ui.AnyModal() && !new_game_.IsOpen() && !show_friends_) app_.RequestReload();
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
    if (reply.activated) account_.Open(ui, true);
    if (account_.ProfileChosen(ui)) OpenProfile("");
}

void HomePage::OpenProfile(const std::string &player) {
    selection_.player = player;
    navigator_.Push("profile");
}

const core::games::LibraryGame *HomePage::GameOf(const core::identity::FriendEntry &f) const {
    if (f.place.empty()) return nullptr;
    const auto &mine = games_.Games();
    const auto it = std::find_if(mine.begin(), mine.end(), [&](const core::games::LibraryGame &g) {
        return g.facts.game && g.facts.game->infinity.sdk != core::games::Sdk::None && g.facts.game->infinity.server_game == f.game;
    });
    return it == mine.end() ? nullptr : &*it;
}

// The game's page, which starts it where the friend is, or shows what it needs first.
void HomePage::JoinFriend(const core::identity::FriendEntry &f) {
    const core::games::LibraryGame *game = GameOf(f);
    if (!game) return;
    show_friends_ = false;
    selection_.game_id = game->entry.game_id;
    selection_.room = f.place;
    navigator_.Push("game");
}

const core::games::LibraryGame *HomePage::GameOf(const core::identity::Invitation &inv) const {
    const auto &mine = games_.Games();
    const auto it = std::find_if(mine.begin(), mine.end(), [&](const core::games::LibraryGame &g) {
        return g.facts.game && g.facts.game->infinity.server_game == inv.game;
    });
    return it == mine.end() ? nullptr : &*it;
}

// To the friend, where they can be followed; else to the game, which finds the invitation when it starts.
void HomePage::Answer(const core::identity::Invitation &inv) {
    for (const core::identity::FriendEntry &f : friends_.Now().friends)
        if (f.name == inv.from && f.game == inv.game && GameOf(f)) return JoinFriend(f);
    const core::games::LibraryGame *game = GameOf(inv);
    if (!game) return;
    show_friends_ = false;
    selection_.game_id = game->entry.game_id;
    selection_.room.clear();
    navigator_.Push("game");
}

void HomePage::Invitations(kit::Ui &ui) {
    const auto now = friends_.Now();
    const std::string pressed = ui.TakeToastPress("home.invited.");
    uint64_t latest = told_;
    for (const core::identity::Invitation &inv : now.invitations) {
        kit::ToastSpec card;
        card.id = "home.invited." + inv.from + "." + inv.game;
        const bool can = GameOf(inv) && !Busy();
        if (pressed == card.id && can) Answer(inv);
        latest = std::max(latest, inv.at);
        if (inv.at <= told_ || show_friends_) continue; // the sidebar lists it
        const std::string called = friends_.Called(inv);
        card.title = called.empty() ? inv.from : friends_.GameName(inv.game, inv.game_name);
        card.body = called.empty() ? friends_.Words(inv) : called; // it names who calls
        card.avatar = true;
        card.avatar_name = inv.from;
        card.pressable = can;
        card.stay_ms = 9000;
        ui.Toast(card);
        shown_.push_back(card.id);
        toasts_ = &ui.toasts;
    }
    told_ = latest;
}

// The cards go with Home, where their button works; the Friends list still has the invitations.
void HomePage::PutCardsAway() {
    for (const std::string &id : shown_) toasts_->Dismiss(id);
    shown_.clear();
}

// Each game on Home as either layout shows it, then "Add a game" while a game is left to add.
std::vector<HomePage::Shelved> HomePage::Shelf() {
    // a setup that finished changes what the games say
    const auto setup = games_.Setup();
    if (setup.revision != seen_setup_ && setup.phase != core::games::SetupSnapshot::Phase::Running) {
        seen_setup_ = setup.revision;
        games_.Refresh();
    }
    const auto playing = games_.Playing();
    const bool busy_play = playing.phase == core::games::PlaySnapshot::Phase::Running ||
                           playing.phase == core::games::PlaySnapshot::Phase::Preparing;
    const core::online::OnlineSnapshot online = shell_.online.Snapshot();

    std::vector<const core::games::LibraryGame *> games; // the last played first
    for (const core::games::LibraryGame &g : games_.Games()) games.push_back(&g);
    shell_.played.Sort(games, [](const core::games::LibraryGame *g) { return g->entry.game_id; });
    std::vector<Shelved> out;
    for (const core::games::LibraryGame *game : games) {
        const core::games::LibraryGame &g = *game;
        Shelved s;
        s.stop = "home.game." + g.entry.game_id;
        s.game_id = g.entry.game_id;
        s.name = g.facts.game->Name();
        s.seed = g.facts.game->infinity.tile_seed;
        s.square = art_.Get(g.entry.game_id, ArtKind::Square);
        s.cover = art_.Get(g.entry.game_id, ArtKind::Cover);
        if (setup.phase == core::games::SetupSnapshot::Phase::Running && games_.SetupGame() == g.entry.game_id) {
            s.state = Str(text_.Get("home.tile.setting_up"));
            s.progress = static_cast<float>(setup.overall);
        } else if (busy_play && playing.game_id == g.entry.game_id) {
            s.state = Str(text_.Get("home.tile.playing"));
        } else {
            s.state = Str(text_.Get(g.ReadyToPlay() ? "home.tile.ready" : "home.tile.needs_setup"));
            s.ready = g.ReadyToPlay();
            s.alert = !s.ready;
        }
        s.crossplay = CrossPlayTip(text_, games_.Extras(g.entry.game_id).get());
        if (g.entry.origin == core::games::LibraryEntry::Origin::RecompLauncher) s.footer = Str(text_.Get("home.tile.from_rl"));
        // how many play it now, on every server (the network's status)
        if (const auto it = online.games.find(g.facts.game->infinity.server_game); online.known && it != online.games.end())
            s.badge = Fill(text_, "home.tile.online", {{"count", std::to_string(it->second.players)}});
        out.push_back(std::move(s));
    }
    if (games_.Games().size() < games_.Catalog().All().size()) { // every game is on Home already: nothing to add
        Shelved add;
        add.stop = "home.add_game";
        add.name = Str(text_.Get("home.add_game"));
        add.state = Str(text_.Get("home.add_game.subtitle"));
        add.seed = "#2";
        for (const auto &game : games_.Catalog().All())
            if (shell_.new_games.IsNew(game.Id()) && !games_.Find(game.Id())) add.badge = Str(text_.Get("add.new"));
        out.push_back(std::move(add));
    }
    return out;
}

void HomePage::Open(const Shelved &s) {
    if (s.game_id.empty()) {
        navigator_.Push("addgame");
        return;
    }
    selection_.game_id = s.game_id;
    navigator_.Push("game");
}

void HomePage::Library(kit::Ui &ui, float top, float bottom) {
    const float m = ui.theme.m.margin;
    const std::string title = Str(text_.Get("home.your_games"));
    ui.Text(kit::Weight::Regular, 36, m + 4, top - 70, ui.theme.pal.accent, title);
    if (shell_.library.State() != core::games::LibraryState::Here) return NoGames(ui, top);
    if (const size_t missing = shell_.library.Missing()) { // beside the title: games of the player's that the list does not have
        const float x = m + 4 + ui.TextWidth(kit::Weight::Regular, 36, title) + 32;
        ui.TextFit(kit::Weight::Regular, 24, x, top - 61, ui.theme.pal.text_muted, Fill(text_, "home.games.missing", {{"count", std::to_string(missing)}}), ui.W() - m - x);
    }
    const std::vector<Shelved> shelf = Shelf();
    ui.BeginGroup("home.library");
    if (layout_.Desktop()) Grid(ui, shelf, top, bottom);
    else Row(ui, shelf, top, bottom);
    ui.EndGroup();
}

// The launcher has no game yet: the list of them is on its way, or did not come.
void HomePage::NoGames(kit::Ui &ui, float top) {
    using State = core::games::LibraryState;
    const State state = shell_.library.State();
    const float x = ui.theme.m.margin + 4, w = std::min(1300.0f, ui.W() - 2 * x);
    float y = top;
    std::string words = Fill(text_, state == State::Asking ? "home.games.asking" : state == State::NoAnswer ? "home.games.offline" : "home.games.none");
    if (shell_.library.Missing()) words += " " + Fill(text_, "home.games.kept");
    if (state == State::Asking) ui.Spinner(x + 18, y + 22, 36);
    y += ui.TextWrap(kit::Weight::Regular, 30, state == State::Asking ? x + 60 : x, y, ui.theme.pal.text, words, w, 44) + 28;
    if (state == State::Asking) return;
    kit::ButtonSpec again;
    again.id = "home.games.again", again.label = Fill(text_, "setup.retry"), again.kind = kit::ButtonKind::Primary, again.is_default = true;
    if (ui.Button(again, x, y).activated) shell_.library.AskAgain();
}

// Big screen: one row of tiles as tall as the room above the dock lets the focused one be. The focused tile grows from its left edge and the others make room; the row slides so
// the focus keeps the second place (where the second tile stands when the row starts), but never past either end: at
// the start the focus walks to the first tile, at the end to the last.
void HomePage::Row(kit::Ui &ui, const std::vector<Shelved> &shelf, float top, float bottom) {
    const float m = ui.theme.m.margin;
    int focus = -1;
    for (size_t i = 0; i < shelf.size(); ++i)
        if (ui.Focused(shelf[i].stop)) focus = static_cast<int>(i);
    if (focus >= 0) row_focus_ = focus;
    const float tile = std::clamp((bottom - top - 16) / kGrow, 240.0f, 720.0f); // 16: the focus ring's room below
    const float gap = ui.theme.m.tile_gap, count = static_cast<float>(shelf.size());
    const float row = count * tile + std::max(0.0f, count - 1) * gap + (kGrow - 1) * tile; // with one tile grown
    const float end = std::max(0.0f, row - (ui.W() - 2 * m));
    float x = m - ui.Follow("home.row", std::clamp(static_cast<float>(row_focus_ - 1) * (tile + gap), 0.0f, end));
    for (size_t i = 0; i < shelf.size(); ++i) {
        const Shelved &s = shelf[i];
        kit::TileSpec spec;
        spec.id = s.stop;
        spec.title = s.name;
        spec.subtitle = s.state;
        spec.seed = s.seed;
        spec.icon = s.game_id.empty() ? "plus" : "play";
        // the art carries the game's logo: no title written over it
        if (s.square) spec.image = s.square.id, spec.image_w = s.square.w, spec.image_h = s.square.h, spec.title.clear();
        spec.progress = s.progress;
        spec.alert = s.alert;
        spec.footer = s.footer;
        spec.badge = s.badge;
        if (!s.crossplay.empty()) spec.mark = Fill(text_, "game.crossplay"), spec.mark_tip = s.crossplay;
        spec.is_default = i == 0;
        spec.width = spec.height = tile;
        spec.scale = 1 + (kGrow - 1) * ui.Follow(s.stop + "#grow", static_cast<int>(i) == focus ? 1000.0f : 0.0f, 0.06f) / 1000;
        if (ui.Tile(spec, x, top).activated) Open(s);
        x += tile * spec.scale + gap;
    }
}

// Desktop: the games' box art in a grid, as tall as the room above the dock lets one row of cards be.
void HomePage::Grid(kit::Ui &ui, const std::vector<Shelved> &shelf, float top, float bottom) {
    const auto &pal = ui.theme.pal;
    const float m = ui.theme.m.margin, gap = 32, x0 = m, x1 = ui.W() - m;
    const float extra = cards::CoverHeight(0); // a card's height besides its art
    const float fit = (bottom - top - 16 - extra) / 1.5f;
    const float want = std::clamp(fit, 180.0f, 280.0f);
    const int cols = std::max(1, static_cast<int>((x1 - x0 + gap) / (want + gap)));
    const float cw = std::min(want, (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols));
    const float ch = cards::CoverHeight(cw);
    kit::ScrollSpec spec;
    spec.fade = 40;
    const float off = ui.BeginScroll("home.grid", kit::Rect{x0 - 30, top - 20, x1 + 30, bottom}, spec);
    for (size_t i = 0; i < shelf.size(); ++i) {
        const Shelved &s = shelf[i];
        cards::Cover cover;
        cover.id = s.stop;
        cover.name = s.name;
        cover.state = s.state;
        cover.dot = s.game_id.empty() ? 0 : s.ready ? pal.good : s.alert ? pal.warn : pal.accent;
        cover.badge = s.badge;
        if (!s.crossplay.empty()) cover.mark = Fill(text_, "game.crossplay"), cover.mark_tip = s.crossplay;
        cover.progress = s.progress;
        cover.icon = s.game_id.empty() ? "plus" : "play";
        const Picture &pic = s.cover ? s.cover : s.square;
        if (pic) cover.image = pic.id, cover.image_w = pic.w, cover.image_h = pic.h;
        cover.flags = i == 0 ? kit::kStopDefault : 0u;
        const int col = static_cast<int>(i) % cols, line = static_cast<int>(i) / cols;
        const float cx = x0 + static_cast<float>(col) * (cw + gap), cy = top - off + static_cast<float>(line) * (ch + gap);
        if (cards::DrawCover(ui, cover, cx, cy, cw).activated) Open(s);
    }
    const int lines = (static_cast<int>(shelf.size()) + cols - 1) / cols;
    ui.EndScroll(20 + static_cast<float>(lines) * (ch + gap) - gap + 16); // the focus ring's room above and below
}
void HomePage::Dock(kit::Ui &ui, float y) {
    std::vector<kit::DockSpec> buttons;
    // what's new: the launcher's changelog; the red dot while a newer version is out
    const auto update = shell_.updates.Snapshot();
    const bool newer = update.phase == core::update::UpdateSnapshot::Phase::Available;
    kit::DockSpec bell;
    bell.id = "dock.whatsnew", bell.icon = "bell";
    bell.label = Str(text_.Get(newer ? "home.whatsnew.update" : "home.whatsnew"));
    bell.tip = bell.label;
    bell.dot = newer, bell.badge_colour = ui.theme.pal.bad;
    buttons.push_back(bell);
    kit::DockSpec settings;
    settings.id = "dock.settings", settings.icon = "settings", settings.label = Str(text_.Get("home.settings"));
    buttons.push_back(settings);
    if (!app_.FullscreenOnly()) { // Game Mode is full screen, with nothing to switch
        kit::DockSpec screen;
        screen.id = "dock.fullscreen", screen.icon = app_.IsFullscreen() ? "window" : "fullscreen";
        screen.label = Str(text_.Get(app_.IsFullscreen() ? "home.window" : "home.fullscreen"));
        screen.tint = kit::kTintFullscreen;
        buttons.push_back(screen);
    }
    kit::DockSpec quit;
    quit.id = "dock.quit", quit.icon = "exit", quit.label = Str(text_.Get("home.quit")), quit.tint = kit::kTintQuit;
    buttons.push_back(quit);

    const int pressed = ui.Dock("home.dock", buttons, ui.W() / 2, y);
    if (pressed < 0 || static_cast<size_t>(pressed) >= buttons.size()) return;
    const std::string &id = buttons[static_cast<size_t>(pressed)].id;
    if (id == "dock.whatsnew") navigator_.Push("whatsnew");
    else if (id == "dock.settings") navigator_.Push("settings");
    else if (id == "dock.fullscreen") app_.ToggleFullscreen();
    else if (id == "dock.quit") app_.RequestQuit();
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
