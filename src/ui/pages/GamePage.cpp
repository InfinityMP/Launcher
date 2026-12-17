#include "ui/pages/GamePage.h"

#include <algorithm>
#include <format>
#include <system_error>

#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace fs = std::filesystem;
using cards::Mix;
using cards::WithAlpha;
using core::games::PlaySnapshot;
using core::games::SetupSnapshot;

namespace {

const char *StageKey(SetupSnapshot::Stage s) {
    switch (s) {
    case SetupSnapshot::Stage::Download: return "setup.stage.download";
    case SetupSnapshot::Stage::Unpack: return "setup.stage.unpack";
    case SetupSnapshot::Stage::Mod: return "setup.stage.mod";
    case SetupSnapshot::Stage::Build:
    case SetupSnapshot::Stage::None: break;
    }
    return "setup.stage.build";
}

std::string FileUrl(const fs::path &folder) {
    std::string p = core::platform::ToUtf8(folder);
    std::replace(p.begin(), p.end(), '\\', '/');
    return p.starts_with('/') ? "file://" + p : "file:///" + p;
}

using TabDef = GamePage::TabDef;

constexpr TabDef kTabs[] = {
    {GamePage::Tab::Overview, "overview", "home", "game.tab.overview"},
    {GamePage::Tab::Lobbies, "lobbies", "friends", "game.tab.lobbies"},
    {GamePage::Tab::Board, "board", "trophy", "game.tab.board"},
    {GamePage::Tab::Servers, "servers", "server", "game.tab.servers"},
};

} // namespace

GamePage::GamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
                   core::online::IServerDirectory &servers, core::online::IServerChoice &server_choice, core::online::IGameCommunity &community,
                   IRemotePictures &pictures, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), games_(games), art_(art), selection_(selection), community_(community), pictures_(pictures), text_(text),
      view_(pictures, servers, server_choice, text) {}

void GamePage::OnEnter() {
    games_.Refresh();
    if (shown_game_ != selection_.game_id) shown_game_ = selection_.game_id, tab_ = Tab::Overview, scope_.clear();
    for (const TabDef &t : kTabs)
        if (!selection_.tab.empty() && selection_.tab == t.key) tab_ = t.tab;
    selection_.tab.clear();
}

void GamePage::Frame(kit::Ui &ui) {
    // a setup or a game that ended changes the folder: look at it again
    const SetupSnapshot setup = games_.Setup();
    const PlaySnapshot play = games_.Playing();
    if ((setup.revision != seen_setup_ && setup.phase != SetupSnapshot::Phase::Running) ||
        (play.revision != seen_play_ && play.phase == PlaySnapshot::Phase::Ended)) {
        seen_setup_ = setup.revision, seen_play_ = play.revision;
        games_.Refresh();
    }
    const core::games::LibraryGame *found = games_.Find(selection_.game_id);
    if (!found) {
        navigator_.Pop(); // removed, or never there
        return;
    }
    // a copy: setting up or removing it refreshes the library under this frame
    const core::games::LibraryGame game = *found;
    const core::games::LibraryGame &g = game;
    const core::games::SetupPlan plan = games_.Plan(g.entry.game_id);
    const auto &m = ui.theme.m;
    const auto &profile = g.facts.game->infinity;
    const uint32_t accent = profile.accent ? profile.accent : ui.theme.pal.accent;
    core::online::CommunitySnapshot community;
    if (!profile.server_game.empty()) community = community_.Snapshot(profile.server_game, scope_);

    // the tabs this game has: its community's only when it is on the network
    std::vector<TabDef> tabs{kTabs[0]};
    if (!profile.server_game.empty()) {
        tabs.push_back(kTabs[1]);
        tabs.push_back(kTabs[2]);
        if (profile.mod && profile.mod->online) tabs.push_back(kTabs[3]);
    }
    int at = static_cast<int>(std::find_if(tabs.begin(), tabs.end(), [&](const TabDef &t) { return t.tab == tab_; }) - tabs.begin());
    if (at >= static_cast<int>(tabs.size())) at = 0, tab_ = Tab::Overview;
    if (tabs.size() > 1 && !ui.AnyModal() && (ui.Pressed(kit::Pad::LB) || ui.Pressed(kit::Pad::RB))) { // the shoulders: the tab before / after
        const int n = static_cast<int>(tabs.size());
        at = (at + (ui.Pressed(kit::Pad::RB) ? 1 : n - 1)) % n;
        tab_ = tabs[static_cast<size_t>(at)].tab;
        ui.SetFocus(std::string("game.tab.") + tabs[static_cast<size_t>(at)].key);
    }

    // one page that scrolls, as a store's: the hero, the bar with Play, the tabs and what they show
    const float bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("game.page", kit::Rect{0, 0, ui.W(), bottom});
    const float y0 = -off, hero = std::clamp(ui.H() * 0.46f, 420.0f, 640.0f);
    const float inset = std::max(m.margin + 8, (ui.W() - 2000) / 2), x0 = inset, x1 = ui.W() - inset;
    Hero(ui, g, community, accent, y0, y0 + hero);
    float y = y0 + hero - 76; // the bar sits on the hero's fade
    y += ActionBar(ui, g, plan, community, accent, x0, y, x1);
    y += Notes(ui, g, plan, x0 + 8, y + 18, x1);
    y += 36;
    if (tabs.size() > 1) y += Tabs(ui, tabs, accent, x0, y, x1);
    switch (tab_) {
    case Tab::Lobbies: y += view_.Lobbies(ui, community, accent, x0, y, x1); break;
    case Tab::Board: y += view_.Board(ui, community, accent, &scope_, x0, y, x1); break;
    case Tab::Servers: {
        const bool playing = play.game_id == g.entry.game_id &&
                             (play.phase == PlaySnapshot::Phase::Running || play.phase == PlaySnapshot::Phase::Preparing);
        y += view_.Servers(ui, profile, !playing, accent, x0, y, x1);
        break;
    }
    case Tab::Overview: y += Overview(ui, g, plan, community, accent, x0, y, x1); break;
    }
    ui.EndScroll(y + off + 60);
    Modals(ui, g);

    std::vector<kit::Hint> hints = {{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}};
    if (tabs.size() > 1) hints.insert(hints.begin(), {{kit::Pad::LB, ""}, {kit::Pad::RB, Fill(text_, "game.tabs")}});
    ui.HintBar(hints);
}

// The game's picture across the page, fading into it, its logo at the bottom left and who plays it now at the right.
void GamePage::Hero(kit::Ui &ui, const core::games::LibraryGame &g, const core::online::CommunitySnapshot &c, uint32_t accent, float top,
                    float bottom) {
    const auto &pal = ui.theme.pal;
    const std::string &id = g.entry.game_id;
    const float height = bottom - top;
    const uint32_t bg = pal.background & 0x00FFFFFFu;
    if (const Picture hero = art_.Get(id, ArtKind::Hero)) {
        ui.Image(hero.id, hero.w, hero.h, 0, top, ui.W(), bottom);
        ui.RectGradient(0, top, ui.W() * 0.7f, bottom, bg | 0x99000000u, bg, 0); // the logo's side, darker
        ui.RectFade(0, top, ui.W(), top + height * 0.18f, bg | 0x66000000u, bg);
        ui.RectFade(0, top + height * 0.45f, ui.W(), bottom + 1, bg, pal.background);
    } else {
        ui.RectGradient(0, top, ui.W(), bottom, Mix(pal.background, accent, 0.35f), pal.background, 0);
    }
    const float x = std::max(ui.theme.m.margin + 8, (ui.W() - 2000) / 2) + 8;
    const float logo_bottom = bottom - 110;
    if (const Picture logo = art_.Get(id, ArtKind::Logo)) {
        const float w = std::min(std::min(200.0f, height * 0.38f) * logo.w / logo.h, ui.W() * 0.38f), h = w * logo.h / logo.w;
        ui.Image(logo.id, logo.w, logo.h, x, logo_bottom - h, x + w, logo_bottom);
    } else {
        ui.Text(kit::Weight::ExtraBold, 80, x, logo_bottom - 80 * kit::kLine, 0xFFFFFFFF, g.facts.game->Name());
    }
    if (c.lobbies && c.lobbies->online > 0) {
        cards::Chip live;
        live.text = Fill(text_, "game.hero.playing", {{"count", std::to_string(c.lobbies->online)}});
        live.fill = 0x99000000u;
        live.fg = 0xFFFFFFFF;
        live.dot = pal.good;
        live.height = 50;
        live.em = 24;
        live.weight = kit::Weight::Bold;
        const float x1 = ui.W() - x;
        cards::DrawChip(ui, live, x1 - cards::ChipWidth(ui, live), logo_bottom - 50);
    }
    (void)accent;
}

// Play (or Set up, Update, Stop, Cancel) in the game's colour, what is known of it beside it (or the setup's progress)
// and its other actions as buttons at the right; their name under the one in focus.
float GamePage::ActionBar(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, const core::online::CommunitySnapshot &c,
                          uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const std::string &id = g.entry.game_id;
    const SetupSnapshot setup = games_.Setup();
    const PlaySnapshot play = games_.Playing();
    const bool mine = games_.SetupGame() == id;
    const bool setting_up = setup.phase == SetupSnapshot::Phase::Running;
    const bool playing = (play.phase == PlaySnapshot::Phase::Running || play.phase == PlaySnapshot::Phase::Preparing) && play.game_id == id;
    const bool ready = g.ReadyToPlay() && plan.Empty();
    const float h = 140, cy = y + h / 2;
    const kit::Rect band{x0, y, x1, y + h};
    ui.RectFill(band.x0, band.y0, band.x1, band.y1, WithAlpha(pal.surface_alt, 0.9f), 26);
    ui.RectLine(band.x0, band.y0, band.x1, band.y1, WithAlpha(pal.rule, 0.9f), 26, 1.5f);

    // the main button
    enum class Main { Play, Setup, Stop, Cancel } main = playing ? Main::Stop : setting_up && mine ? Main::Cancel : ready ? Main::Play : Main::Setup;
    const bool enabled = main != Main::Setup || (!setting_up && plan.blocker.empty());
    std::string icon = "fill.play", label = Fill(text_, "game.play");
    uint32_t fill = accent;
    if (main == Main::Setup) icon = "download", label = Fill(text_, g.facts.installed && !plan.swap ? "game.setup.update" : "game.setup");
    if (main == Main::Stop) icon = "stop", label = Fill(text_, "game.stop"), fill = pal.bad;
    if (main == Main::Cancel) icon = "close", label = Fill(text_, "setup.cancel"), fill = Mix(pal.surface_alt, pal.text, 0.12f);
    const uint32_t fg = cards::OnColour(fill);
    const float bw = std::max(340.0f, ui.TextWidth(kit::Weight::ExtraBold, 36, label) + 150), bh = 100;
    const kit::Rect b{x0 + 20, cy - bh / 2, x0 + 20 + bw, cy + bh / 2};
    const kit::Reply r = ui.Stop("game.main", b, kit::kStopDefault | (enabled ? 0u : kit::kStopInert));
    if (r.focused) {
        ui.RectFill(b.x0 - 14, b.y0 - 14, b.x1 + 14, b.y1 + 14, WithAlpha(fill, 0.22f), 30);
        ui.FocusRing(b.x0 - 8, b.y0 - 8, b.x1 + 8, b.y1 + 8, 24, 0, ui.theme.m.ring);
    }
    {
        const float keep = ui.SetAlpha(ui.Alpha() * (enabled ? 1.0f : 0.45f));
        ui.RectGradient(b.x0, b.y0, b.x1, b.y1, Mix(fill, 0xFFFFFFFF, 0.12f), fill, 18);
        ui.HoverFill("game.main", b.x0, b.y0, b.x1, b.y1, 18);
        const float tw = ui.TextWidth(kit::Weight::ExtraBold, 36, label), total = 44 + 18 + tw, ix = (b.x0 + b.x1 - total) / 2;
        if (icon.starts_with("fill.")) ui.IconFill(icon, ix, cy - 22, 44, fg, fill);
        else ui.Icon(icon, ix, cy - 22, 44, fg, 2.6f);
        ui.Text(kit::Weight::ExtraBold, 36, ix + 44 + 18, cy - 36 * kit::kLine / 2, fg, label);
        ui.SetAlpha(keep);
    }
    if (r.activated && enabled) {
        error_code_.clear();
        if (main == Main::Play) {
            core::games::LaunchContext context;
            context.big_picture = app_.IsFullscreen() || games_.System().steam_deck;
            std::string error;
            if (!games_.Play(id, context, &error)) error_code_ = error;
        } else if (main == Main::Stop) {
            games_.StopPlaying();
        } else if (main == Main::Cancel) {
            games_.CancelSetup();
        } else {
            BeginSetup(ui, g, plan);
        }
    }

    // the other actions, at the right
    struct Action {
        const char *id, *icon, *label;
        bool enabled, destructive;
    };
    const Action actions[] = {
        {"game.settings", "settings", "game.settings", g.facts.installed && !playing, false},
        {"game.folders", "folder", "game.folders", !playing && !(setting_up && mine), false},
        {"game.open", "file", "game.open_folder", true, false},
        {"game.remove", "trash", "game.remove", !(setting_up && mine) && !playing, true},
    };
    const float ib = 78, gap = 14;
    float ix = x1 - 24 - ib;
    const float icons_x0 = x1 - 24 - 4 * ib - 3 * gap;
    std::string named;
    float named_x = 0;
    for (int i = 3; i >= 0; --i, ix -= ib + gap) {
        const Action &a = actions[i];
        const kit::Rect ir{ix, cy - ib / 2, ix + ib, cy + ib / 2};
        const kit::Reply ar = cards::Card(ui, a.id, ir, Mix(pal.surface_alt, pal.text, 0.07f), 0, 18, a.enabled ? 0u : kit::kStopInert);
        const float keep = ui.SetAlpha(ui.Alpha() * (a.enabled ? 1.0f : 0.4f));
        ui.Icon(a.icon, ix + (ib - 40) / 2, cy - 20, 40, a.destructive ? pal.bad : pal.text, 2.2f);
        ui.SetAlpha(keep);
        if (ar.focused || ar.hovered) named = Fill(text_, a.label), named_x = ix + ib / 2;
        if (!ar.activated || !a.enabled) continue;
        if (std::string(a.id) == "game.settings") navigator_.Push("gamesettings");
        else if (std::string(a.id) == "game.folders") navigator_.Push("gamefolders");
        else if (std::string(a.id) == "game.open") {
            std::error_code ec;
            fs::create_directories(g.facts.install, ec);
            app_.OpenUrl(FileUrl(g.facts.install));
        } else {
            kit::ModalSpec modal;
            modal.id = "game.remove.modal";
            modal.title = Fill(text_, "game.remove.title", {{"game", g.facts.game->Name()}});
            modal.body = Fill(text_, "game.remove.body");
            kit::ModalAction yes;
            yes.label = Fill(text_, "game.remove.confirm");
            yes.kind = kit::ButtonKind::Danger;
            modal.actions = {yes};
            modal.bottom = Fill(text_, "common.cancel");
            ui.OpenModal(modal);
        }
    }
    if (!named.empty()) { // the focused button's name, in a pill under it
        cards::Chip chip;
        chip.text = named;
        chip.fill = pal.toast;
        chip.fg = pal.text;
        chip.height = 42;
        chip.em = 21;
        const float w = cards::ChipWidth(ui, chip), cx = std::min(named_x - w / 2, x1 - w);
        cards::DrawChip(ui, chip, cx, band.y1 + 12);
    }

    // between them: the setup's progress, or what is known of the game
    const float sx0 = b.x1 + 56, sx1 = icons_x0 - 48;
    if (main == Main::Cancel) {
        Progress(ui, setup, sx0, cy, sx1, accent);
        return h;
    }
    const auto &facts = g.facts;
    struct Stat {
        std::string label, value;
        uint32_t dot;
        bool busy;
    };
    std::vector<Stat> stats;
    if (playing) stats.push_back({Fill(text_, "game.stat.state"), Fill(text_, "game.playing"), 0, true});
    if (facts.installed && !facts.version.empty()) stats.push_back({Fill(text_, "game.stat.version"), facts.version, 0, false});
    if (const auto &mod = facts.game->infinity.mod)
        stats.push_back({Fill(text_, "game.stat.mod"), mod->name + (facts.mod_version.empty() ? "" : " " + facts.mod_version), 0, false});
    if (const std::string server = view_.ServerInUse(facts.game->infinity); !server.empty())
        stats.push_back({Fill(text_, "game.stat.server"), server, 0, false});
    if (c.lobbies) stats.push_back({Fill(text_, "game.stat.online"), std::to_string(c.lobbies->online), pal.good, false});
    float sx = sx0;
    for (const Stat &s : stats) {
        const float lw = ui.TextWidth(kit::Weight::Bold, 19, s.label), vw = ui.TextWidth(kit::Weight::Bold, 28, s.value) + (s.dot || s.busy ? 24 : 0);
        const float w = std::max(lw, vw);
        if (sx + std::min(w, 160.0f) > sx1) break;
        ui.Text(kit::Weight::Bold, 19, sx, cy - 38, pal.text_faint, s.label);
        float vx = sx;
        if (s.busy) ui.Spinner(vx + 9, cy + 20, 18), vx += 26;
        else if (s.dot) ui.Disc(vx + 6, cy + 20, 6, s.dot), vx += 22;
        ui.TextFit(kit::Weight::Bold, 28, vx, cy - 2, pal.text, s.value, sx1 - vx);
        sx += w + 64;
    }
    return h;
}

// The setup at work, in the bar: what it does, how far, and its detail (bytes and speed while it downloads).
void GamePage::Progress(kit::Ui &ui, const SetupSnapshot &s, float x0, float cy, float x1, uint32_t accent) {
    const auto &pal = ui.theme.pal;
    const std::string percent = std::format("{}%", static_cast<int>(s.overall * 100));
    const float pw = ui.TextWidth(kit::Weight::ExtraBold, 28, percent);
    ui.TextFit(kit::Weight::Bold, 26, x0, cy - 46, pal.text, Fill(text_, StageKey(s.stage)), x1 - x0 - pw - 20);
    ui.Text(kit::Weight::ExtraBold, 28, x1 - pw, cy - 48, Mix(accent, pal.text, 0.2f), percent);
    ui.RectFill(x0, cy - 6, x1, cy + 6, Mix(pal.surface_alt, pal.text, 0.12f), 6);
    const float fill = (x1 - x0) * static_cast<float>(std::clamp(s.overall, 0.0, 1.0));
    if (fill > 0) ui.RectFill(x0, cy - 6, std::max(x0 + 12, x0 + fill), cy + 6, accent, 6);
    std::string detail = s.label;
    // a setup's own step ("romfs"): its words in the player's language, when the catalog has them
    if (const auto step = text_.Find("setup.step." + s.label); step && !s.label.empty()) detail = std::string(*step);
    if (s.stage == SetupSnapshot::Stage::Download && s.total)
        detail = std::format("{} / {}", BytesText(s.received), BytesText(s.total)) +
                 (s.bytes_per_second > 0 ? std::format(" · {}/s", BytesText(static_cast<uint64_t>(s.bytes_per_second))) : "");
    if (!detail.empty()) ui.TextFit(kit::Weight::Regular, 22, x0, cy + 18, pal.text_muted, detail, x1 - x0);
}

// Under the bar: what Play needs first, why it could not start, how the game ended, or how the setup failed.
float GamePage::Notes(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const std::string &id = g.entry.game_id;
    const SetupSnapshot setup = games_.Setup();
    const PlaySnapshot play = games_.Playing();
    const bool mine = games_.SetupGame() == id;
    const bool setting_up = setup.phase == SetupSnapshot::Phase::Running;
    const float top = y, w = (x1 - x0) * 0.6f;
    if (setting_up && mine) return 0;
    if (mine && (setup.phase == SetupSnapshot::Phase::Failed || setup.phase == SetupSnapshot::Phase::Cancelled))
        y += Failure(ui, setup, x0, y, x0 + w);
    const bool ready = g.ReadyToPlay() && plan.Empty();
    std::string note = ready ? "" : PlanText(g, plan);
    if (!plan.blocker.empty()) note = Fill(text_, "setup.error." + plan.blocker, {{"size", BytesText(g.facts.game->infinity.disk_bytes)}});
    else if (setting_up && !mine) note = Fill(text_, "setup.error.busy");
    if (!error_code_.empty()) {
        const auto known = text_.Find("setup.error." + error_code_);
        note = known ? Fill(text_, "setup.error." + error_code_, {{"detail", error_detail_}}) : error_code_;
    }
    const bool bad = !plan.blocker.empty() || !error_code_.empty();
    if (!note.empty()) y += ui.TextWrap(kit::Weight::Regular, type.caption, x0, y, bad ? pal.bad : pal.text_muted, note, w, type.caption_line) + 8;
    if (play.phase == PlaySnapshot::Phase::Ended && play.game_id == id && play.crashed) {
        std::string crash = play.message.empty() ? Fill(text_, "game.crashed", {{"code", std::to_string(play.exit_code)}}) : play.message;
        if (!play.fatal_line.empty()) crash += "\n" + Fill(text_, "game.ended.fatal", {{"line", play.fatal_line}});
        y += ui.TextWrap(kit::Weight::SemiBold, type.caption, x0, y, pal.warn, crash, w, type.caption_line) + 8;
    }
    return y - top;
}

// The tabs, as pills: the one shown filled in the game's colour; moving the focus onto one shows it.
float GamePage::Tabs(kit::Ui &ui, const std::vector<TabDef> &tabs, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 66;
    float x = x0;
    ui.BeginGroup("game.tabs");
    for (const TabDef &t : tabs) {
        const std::string label = Fill(text_, t.label);
        const float w = 30 + 34 + 14 + ui.TextWidth(kit::Weight::Bold, 28, label) + 34;
        const bool on = t.tab == tab_;
        const kit::Rect r{x, y, x + w, y + h};
        const kit::Reply reply = cards::Card(ui, std::string("game.tab.") + t.key, r, on ? Mix(pal.surface, accent, 0.18f) : 0, on ? WithAlpha(accent, 0.5f) : 0,
                                             h / 2);
        if ((reply.activated || reply.focused) && !on) tab_ = t.tab;
        ui.Icon(t.icon, x + 30, y + (h - 34) / 2, 34, on ? Mix(accent, pal.text, 0.25f) : pal.text_muted, 2.2f);
        ui.Text(kit::Weight::Bold, 28, x + 30 + 34 + 14, y + (h - 28 * kit::kLine) / 2, on ? pal.text : pal.text_muted, label);
        x += w + 12;
    }
    ui.EndGroup();
    ui.RectFill(x0, y + h + 20, x1, y + h + 21.5f, pal.rule);
    return h + 21.5f + 40;
}

// What it takes to play at the left; at the right, the player's place and who is online, each opening its tab.
float GamePage::Overview(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, const core::online::CommunitySnapshot &c,
                         uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float mid = x0 + (x1 - x0) * 0.56f, top = y;
    float left = y;
    left += ui.Section(Fill(text_, "game.overview.ready"), x0, left, mid - 30, 0);
    left += Checklist(ui, g, plan, x0, left, mid - 30);
    float right = y;
    const float rx0 = mid + 30, rx1 = x1;
    if (c.board && c.board->me) {
        const auto &me = *c.board->me;
        const float h = 170;
        const kit::Reply r = cards::Card(ui, "game.overview.place", kit::Rect{rx0, right, rx1, right + h}, pal.surface, WithAlpha(pal.rule, 1), 24);
        if (r.activated) tab_ = Tab::Board;
        ui.Text(kit::Weight::Bold, 20, rx0 + 30, right + 24, pal.text_faint, Fill(text_, "game.overview.place"));
        kit::Art face;
        face.avatar = true, face.round = true, face.name = me.name, face.image = pictures_.Avatar(me.avatar).id;
        ui.DrawArt(face, rx0 + 30, right + 62, 80);
        const std::string rank = "#" + cards::Thousands(me.rank);
        ui.Text(kit::Weight::ExtraBold, 46, rx0 + 136, right + 58, pal.text, rank);
        const float rw = ui.TextWidth(kit::Weight::ExtraBold, 46, rank);
        const std::string score = c.board->kind == "ranked" ? cards::Thousands(me.points) : cards::Thousands(me.vr) + " VR";
        ui.Text(kit::Weight::Bold, 28, rx0 + 136 + rw + 20, right + 72, Mix(accent, pal.text, 0.25f), score);
        ui.Text(kit::Weight::Regular, 22, rx0 + 136, right + 118, pal.text_muted,
                Fill(text_, "game.overview.place.of", {{"count", cards::Thousands(c.board->total)}}));
        ui.Icon("chevronRight", rx1 - 30 - 32, right + (h - 32) / 2, 32, pal.text_faint, 2.4f);
        right += h + 20;
    }
    if (c.lobbies) {
        const auto &l = *c.lobbies;
        const float h = 170;
        const kit::Reply r = cards::Card(ui, "game.overview.online", kit::Rect{rx0, right, rx1, right + h}, pal.surface, WithAlpha(pal.rule, 1), 24);
        if (r.activated) tab_ = Tab::Lobbies;
        ui.Text(kit::Weight::Bold, 20, rx0 + 30, right + 24, pal.text_faint, Fill(text_, "game.overview.online"));
        ui.Disc(rx0 + 40, right + 88, 9, pal.good);
        const std::string online = std::to_string(l.online);
        ui.Text(kit::Weight::ExtraBold, 46, rx0 + 62, right + 58, pal.text, online);
        ui.Text(kit::Weight::Regular, 22, rx0 + 30, right + 118, pal.text_muted,
                Fill(text_, "game.overview.online.value", {{"lobbies", std::to_string(l.lobbies.size())}, {"searching", std::to_string(l.searching)}}));
        // some of their faces, overlapping
        float fx = rx1 - 30 - 32 - 30;
        int shown = 0;
        for (auto it = l.lobbies.begin(); it != l.lobbies.end() && shown < 6; ++it)
            for (const auto &p : it->players) {
                if (shown >= 6) break;
                kit::Art face;
                face.avatar = true, face.round = true, face.name = p.name, face.image = pictures_.Avatar(p.avatar).id;
                fx -= 44;
                ui.Disc(fx + 30, right + 85, 33, pal.surface);
                ui.DrawArt(face, fx, right + 55, 60);
                ++shown;
            }
        ui.Icon("chevronRight", rx1 - 30 - 32, right + (h - 32) / 2, 32, pal.text_faint, 2.4f);
        right += h + 20;
    }
    return std::max(left, right) - top;
}
float GamePage::Checklist(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y,
                          float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    auto check = [&](const std::string &id, const std::string &label, bool ok, const std::string &value) {
        kit::RowSpec row;
        row.id = "game.check." + id;
        row.label = label;
        row.value = value;
        row.kind = kit::RowKind::Value;
        row.stop = false;
        row.icon = ok ? "check" : "warning";
        row.value_colour = ok ? pal.good : pal.warn;
        y += ui.Row(row, x0, y, x1).h;
    };
    const auto &facts = g.facts;
    std::string files = Fill(text_, facts.installed ? "game.check.files.ok" : "game.check.files.missing");
    if (facts.installed && !facts.version.empty()) files += " · " + facts.version;
    check("files", Fill(text_, "game.check.files"), facts.installed && !plan.swap, files);
    if (plan.swap)
        check("swap", Fill(text_, "game.check.swap"), false, Fill(text_, "game.check.swap.value", {{"repo", facts.repo}}));
    const bool rebuild = facts.set_up && plan.build;
    check("build", Fill(text_, "game.check.build"), facts.set_up && !plan.build,
          Fill(text_, rebuild ? "game.check.build.mod" : facts.set_up ? "game.check.build.ok" : "game.check.build.missing"));
    // the copy read where it is: the player must keep it there (never looked at here: a share answers late)
    if (g.entry.in_place && !g.entry.copy.empty())
        check("copy", Fill(text_, "game.check.copy"), true,
              core::platform::ToUtf8(g.entry.copy.has_filename() ? g.entry.copy.filename() : g.entry.copy.parent_path().filename()));
    if (const auto &mod = facts.game->infinity.mod) {
        std::string value = facts.mod_version.empty() ? Fill(text_, "game.check.mod.missing") : facts.mod_version;
        if (facts.mod_installed && plan.install_mod)
            value = Fill(text_, "game.check.mod.old", {{"have", facts.mod_version.empty() ? "?" : facts.mod_version}, {"want", mod->version}});
        check("mod", Fill(text_, "game.check.mod") + " · " + mod->name, !plan.install_mod, value);
    }
    if (plan.needs_compat_runner) {
        const auto &runners = games_.System().runners;
        const auto it = std::find_if(runners.begin(), runners.end(), [](const auto &r) { return r.kind != core::system::RunnerInfo::Kind::Native; });
        check("runner", Fill(text_, "game.check.runner"), it != runners.end(), it != runners.end() ? it->name : Fill(text_, "game.check.runner.none"));
    }
    return y - top;
}

std::string GamePage::PlanText(const core::games::LibraryGame &g, const core::games::SetupPlan &plan) const {
    const auto &profile = g.facts.game->infinity;
    if (plan.package)
        return Fill(text_, "game.plan.download",
                    {{"size", BytesText(plan.package->size)}, {"minutes", std::to_string(std::max(profile.setup_minutes, 1))}});
    std::string out;
    if (plan.install_mod) out += Fill(text_, "game.plan.mod");
    if (plan.build) out += (out.empty() ? "" : " ") + Fill(text_, "game.plan.build");
    return out;
}

float GamePage::Failure(kit::Ui &ui, const SetupSnapshot &s, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float top = y;
    if (s.phase == SetupSnapshot::Phase::Cancelled) {
        ui.Text(kit::Weight::SemiBold, type.body, x0, y, pal.text_muted, Fill(text_, "setup.error.cancelled"));
        return type.body_line + 20;
    }
    ui.Icon("warning", x0, y + 2, 34, pal.bad, 2.4f);
    ui.Text(kit::Weight::SemiBold, type.body, x0 + 50, y, pal.bad, Fill(text_, "setup.error.title"));
    y += type.body_line + 6;
    const bool known = text_.Find("setup.error." + s.error_code).has_value();
    std::string why = known ? Fill(text_, "setup.error." + s.error_code, {{"detail", s.error}}) : s.error;
    if (known && s.error_code != "wrong-input" && s.error_code != "missing" && !s.error.empty()) why += "\n" + s.error;
    y += ui.TextWrap(kit::Weight::Regular, type.caption, x0, y, pal.text_muted, why, x1 - x0, type.caption_line) + 20;
    return y - top;
}

void GamePage::BeginSetup(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan) {
    if (plan.swap && !swap_agreed_) {
        kit::ModalSpec modal;
        modal.id = "game.swap";
        modal.title = Fill(text_, "game.swap.title", {{"game", g.facts.game->Name()}});
        modal.paras.push_back({Fill(text_, "game.swap.body", {{"repo", g.facts.repo}}), kit::ModalPara::Plain});
        if (g.entry.origin == core::games::LibraryEntry::Origin::RecompLauncher)
            modal.paras.push_back({Fill(text_, "game.swap.rl"), kit::ModalPara::Warning});
        kit::ModalAction yes;
        yes.label = Fill(text_, "game.swap.confirm");
        yes.kind = kit::ButtonKind::Primary;
        modal.actions = {yes};
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
        return;
    }
    if (!plan.needs_copy) {
        StartSetup({}, g.entry.in_place);
        return;
    }
    // the copy used last time, when it is still there
    std::error_code ec;
    if (!g.entry.copy.empty() && fs::exists(g.entry.copy, ec)) {
        StartSetup(core::platform::ToUtf8(g.entry.copy), g.entry.in_place);
        return;
    }
    const core::games::ManifestInput *input = g.facts.Manifest().Input("game");
    const bool file = input && !input->extensions.empty();
    const bool folder = !input || input->folder || input->extensions.empty();
    if (file && folder) { // both: the player says which they have
        std::string exts;
        for (const std::string &e : input->extensions) exts += (exts.empty() ? "." : ", .") + e;
        kit::ModalSpec modal;
        modal.id = "game.copy.kind";
        modal.title = Fill(text_, "game.copy.kind", {{"game", g.facts.game->Name()}});
        modal.body = input->label;
        modal.choices.push_back({Fill(text_, "game.copy.file", {{"extensions", exts}}), {}, false});
        modal.choices.push_back({Fill(text_, "game.copy.folder"), {}, false});
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
        return;
    }
    PickCopy(g, file);
}

void GamePage::PickCopy(const core::games::LibraryGame &g, bool file) {
    const core::games::ManifestInput *input = g.facts.Manifest().Input("game");
    const std::string title = Fill(text_, "game.copy.pick", {{"game", g.facts.game->Name()}});
    if (!file || !input) {
        app_.PickFolder("game.copy", title);
        return;
    }
    std::string exts;
    for (const std::string &e : input->extensions) exts += (exts.empty() ? "" : ";") + e;
    app_.PickFile("game.copy", title, exts);
}

void GamePage::StartSetup(const std::string &copy, bool in_place) {
    error_code_.clear(), error_detail_.clear();
    std::string error;
    if (!games_.StartSetup(selection_.game_id, core::platform::FromUtf8(copy), in_place, &error)) error_code_ = error;
}

// A game that can read the copy where it is asks how: copied into its folder, or used from where it is (another disk,
// a network share), which needs it kept there.
void GamePage::ChooseCopyMode(kit::Ui &ui, const core::games::LibraryGame &g, const std::string &copy) {
    const auto &profile = g.facts.game->infinity;
    if (!profile.in_place) {
        StartSetup(copy, false);
        return;
    }
    picked_copy_ = copy;
    kit::ModalSpec modal;
    modal.id = "game.copy.mode";
    modal.title = Fill(text_, "game.copy.mode", {{"game", g.facts.game->Name()}});
    modal.body = copy;
    modal.choices.push_back({Fill(text_, "game.copy.mode.link"), Fill(text_, "game.copy.mode.link.hint"), false});
    modal.choices.push_back({Fill(text_, "game.copy.mode.copy"),
                             Fill(text_, "game.copy.mode.copy.hint", {{"size", BytesText(profile.disk_bytes)}}), false});
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
}

void GamePage::Modals(kit::Ui &ui, const core::games::LibraryGame &g) {
    if (const auto picked = app_.TakePicked("game.copy"); picked && !picked->empty()) {
        ChooseCopyMode(ui, g, *picked);
        return;
    }
    if (const auto r = ui.PollModal("game.copy.mode"); r.state == kit::ModalResult::Choice) StartSetup(picked_copy_, r.index == 0);
    if (const auto r = ui.PollModal("game.copy.kind"); r.state == kit::ModalResult::Choice) PickCopy(g, r.index == 0);
    if (const auto r = ui.PollModal("game.swap"); r.state == kit::ModalResult::Action && r.index == 0) {
        swap_agreed_ = true;
        BeginSetup(ui, g, games_.Plan(g.entry.game_id));
    }
    if (const auto r = ui.PollModal("game.remove.modal"); r.state == kit::ModalResult::Action && r.index == 0) {
        games_.Remove(g.entry.game_id);
        navigator_.Pop();
    }
}

} // namespace infinity::ui
