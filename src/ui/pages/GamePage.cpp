#include "ui/pages/GamePage.h"

#include "core/games/NspExtractor.h"
#include "core/games/PlayerFiles.h"
#include "core/games/RecompSupport.h"

#include <algorithm>
#include <format>
#include <system_error>
#include <utility>

#include "core/platform/Paths.h"
#include "ui/explorer/Explorer.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/ModPicker.h"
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
    case SetupSnapshot::Stage::Copy: return "setup.stage.copy";
    case SetupSnapshot::Stage::Extract: return "setup.stage.extract";
    case SetupSnapshot::Stage::Build:
    case SetupSnapshot::Stage::None: break;
    }
    return "setup.stage.build";
}

// A copy's file name as a row's value: without the dump's tags ("Game [0100...][v0].nsp" is "Game") and at most
// `most` characters, so the row's own label stays whole.
std::string CopyName(std::string name, size_t most = 30) {
    if (const size_t tag = name.find(" ["); tag != std::string::npos && tag > 0) name.resize(tag);
    size_t chars = 0, at = 0;
    for (; at < name.size(); ++at)
        if ((static_cast<unsigned char>(name[at]) & 0xC0) != 0x80 && chars++ == most) break;
    if (at < name.size()) name = name.substr(0, at) + "…";
    return name;
}

using TabDef = GamePage::TabDef;

const TabDef kTabs[] = {
    {GamePage::Tab::Lobbies, "lobbies", "friends", "game.tab.lobbies"},
    {GamePage::Tab::Board, "board", "trophy", "game.tab.board"},
    {GamePage::Tab::Mods, "mods", "package", "game.mods"},
    {GamePage::Tab::Servers, "servers", "server", "game.tab.servers"},
    {GamePage::Tab::Install, "install", "package", "game.tab.install"},
};

} // namespace

GamePage::GamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
                   core::online::IServerDirectory &servers, core::online::IServerChoice &server_choice, core::online::IGameCommunity &community,
                   core::update::ILatestReleases &releases, IRemotePictures &pictures, core::mods::IModManager &mods,
                   core::mods::IModSource &mod_source, core::identity::IPrivacyConsent &consent, core::drive::IFileDriveFetch &drive,
                   const core::online::IEndpoints &endpoints, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), games_(games), art_(art), selection_(selection), community_(community), releases_(releases), consent_(consent),
      drive_(drive), endpoints_(endpoints), text_(text),
      view_(pictures, servers, server_choice, text), boards_(view_, community, pictures, text), mods_(app, games, mods, mod_source, pictures, text) {
    // a leaderboard's or a lobby's player: their profile
    view_.on_player = [this](const std::string &name) {
        selection_.player = name;
        navigator_.Push("profile");
    };
    boards_.on_player = view_.on_player;
    view_.on_join = [this](const core::online::Lobby &room) { joining_ = room.code; };
}

void GamePage::OnEnter() {
    games_.Refresh();
    drawn_tab_.reset(); // the mods are looked at again
    if (shown_game_ != selection_.game_id) shown_game_ = selection_.game_id, pick_tab_ = true, scope_.clear(), boards_.Reset(), error_code_.clear(), error_detail_.clear();
    for (const TabDef &t : kTabs)
        if (!selection_.tab.empty() && selection_.tab == t.key) Show(t), pick_tab_ = false;
    selection_.tab.clear();
    if (!selection_.room.empty()) joining_ = std::exchange(selection_.room, "");
    // a release chosen and left (the copy's picker closed): forgotten; the recomp's latest, once per launch
    if (games_.Setup().phase != SetupSnapshot::Phase::Running) games_.ForgetRelease(selection_.game_id);
    if (const core::games::GameDescriptor *game = games_.Catalog().Find(selection_.game_id)) {
        // never older than the versions the game library names (a remembered answer may be hours old)
        releases_.Ask(core::games::RecompRepo(game->infinity), false, game->infinity.version);
        games_.AskApproved(false); // its app's versions, or an online mod it can be played with too
        if (game->infinity.mod && core::games::OwnMod(*game->infinity.mod)) { // its online mod's too
            releases_.Ask(game->infinity.mod->asset.repo, false, game->infinity.mod->version);
            if (const auto *g = games_.Find(selection_.game_id); g && g->entry.pre_releases) releases_.AskList(game->infinity.mod->asset.repo);
        }
    }
}

void GamePage::Frame(kit::Ui &ui) {
    // a setup or a game that ended changes the folder: look at it again
    const SetupSnapshot setup = games_.Setup();
    const PlaySnapshot play = games_.Playing();
    if ((setup.revision != seen_setup_ && setup.phase != SetupSnapshot::Phase::Running) ||
        (play.revision != seen_play_ && play.phase == PlaySnapshot::Phase::Ended)) {
        if (play.revision != seen_play_ && play.phase == PlaySnapshot::Phase::Ended && play.wants_setup) setup_again_ = play.game_id;
        seen_setup_ = setup.revision, seen_play_ = play.revision;
        games_.Refresh();
        drawn_tab_.reset();
    }
    TakeSavesAnswer(ui);
    const core::games::LibraryGame *found = games_.Find(selection_.game_id);
    if (!found) {
        navigator_.Pop(); // removed, or never there
        return;
    }
    // a copy: setting up or removing it refreshes the library under this frame
    const core::games::LibraryGame game = *found;
    const core::games::LibraryGame &g = game;
    AutoQueue(g);
    // its built files no longer fit its program: set up again here, with this page's progress, from the files it was set
    // up from (asked for only when they are gone)
    if (setup_again_ == g.entry.game_id && setup.phase != SetupSnapshot::Phase::Running) {
        setup_again_.clear();
        games_.RequestRebuild(g.entry.game_id);
        error_code_.clear(), error_detail_.clear();
        BeginSetup(ui, g, games_.Plan(g.entry.game_id));
    }
    const core::games::SetupPlan plan = games_.Plan(g.entry.game_id);
    const auto &m = ui.theme.m;
    const auto &profile = g.facts.game->infinity;
    const uint32_t accent = profile.accent ? profile.accent : ui.theme.pal.accent;
    core::online::CommunitySnapshot community;
    if (!profile.server_game.empty()) community = community_.Snapshot(profile.server_game, scope_);

    // the tabs this game has: its community's only when it is on the network, its mods once it is installed with a
    // recomp that loads them, its installation last
    const bool community_tabs = !profile.server_game.empty();
    std::vector<TabDef> tabs;
    for (const TabDef &t : kTabs) {
        if ((t.tab == Tab::Lobbies || t.tab == Tab::Board) ? community_tabs
            : t.tab == Tab::Mods                          ? g.facts.installed && profile.mods.has_value()
            : t.tab == Tab::Servers                       ? community_tabs && profile.mod && profile.mod->online
                                                          : true)
            tabs.push_back(t);
        if (t.tab == Tab::Board) // the game's tabs still to come, after its community's
            for (const core::games::SoonTab &soon : profile.soon_tabs)
                tabs.push_back({Tab::Soon, soon.id, soon.icon.empty() ? "star" : soon.icon, "game.tab." + soon.id, true});
    }
    if (pick_tab_) { // a game opened: what it is ready for, or what it still needs
        pick_tab_ = false;
        if (g.facts.installed && plan.Empty()) Show(tabs.front());
        else tab_ = Tab::Install;
    }
    int at = static_cast<int>(std::find_if(tabs.begin(), tabs.end(), [&](const TabDef &t) { return Shown(t); }) - tabs.begin());
    if (at >= static_cast<int>(tabs.size())) at = 0, Show(tabs.front());
    if (tabs.size() > 1 && !ui.AnyModal() && !(tab_ == Tab::Mods && mods_.DrawerOpen()) && (ui.Pressed(kit::Pad::LB) || ui.Pressed(kit::Pad::RB))) { // the shoulders: the tab before / after
        const int n = static_cast<int>(tabs.size());
        at = (at + (ui.Pressed(kit::Pad::RB) ? 1 : n - 1)) % n;
        Show(tabs[static_cast<size_t>(at)]);
        ui.SetFocus("game.tab." + tabs[static_cast<size_t>(at)].key);
    }

    std::vector<kit::Hint> hints;
    if (tab_ == Tab::Mods && drawn_tab_ != Tab::Mods) mods_.Show(g.entry.game_id);
    drawn_tab_ = tab_;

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
    case Tab::Lobbies:
        view_.room_problem = [&](const core::online::Lobby &room) {
            if (play.phase == PlaySnapshot::Phase::Running || play.phase == PlaySnapshot::Phase::Preparing) return std::string("playing");
            return plan.Empty() ? core::games::RoomProblem(g.facts, room.version, room.taken >= room.capacity) : std::string("setup");
        };
        y += view_.Lobbies(ui, community, accent, x0, y, x1);
        view_.room_problem = nullptr; // of this frame's game
        break;
    case Tab::Board: y += boards_.Draw(ui, profile, community, accent, &scope_, x0, y, x1); break;
    case Tab::Soon: y += Soon(ui, tabs[static_cast<size_t>(at)], accent, x0, y, x1); break;
    case Tab::Mods: y += mods_.Flow(ui, x0 + 8, y, x1 - 8, accent, hints); break;
    case Tab::Servers: {
        const bool playing = play.game_id == g.entry.game_id &&
                             (play.phase == PlaySnapshot::Phase::Running || play.phase == PlaySnapshot::Phase::Preparing);
        y += view_.Servers(ui, profile, !playing, accent, x0, y, x1);
        break;
    }
    case Tab::Install: y += Install(ui, g, plan, x0, y, x1); break;
    }
    ui.EndScroll(y + off + 60);
    if (tab_ == Tab::Mods) mods_.Overlays(ui, hints);
    Modals(ui, g);

    const bool drawer = tab_ == Tab::Mods && mods_.DrawerOpen();
    hints.insert(hints.begin(), {{kit::Pad::Back, Fill(text_, drawer ? "hint.close" : "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
    if (tabs.size() > 1 && !drawer) hints.insert(hints.begin(), {{kit::Pad::LB, ""}, {kit::Pad::RB, Fill(text_, "game.tabs")}});
    ui.HintBar(hints);
}

// Back closes a mod's details or page first.
bool GamePage::OnBack() { return tab_ == Tab::Mods && mods_.Back(); }

// The game's picture across the page, fading into it, its logo at the bottom left and who plays it now at the right.
void GamePage::Hero(kit::Ui &ui, const core::games::LibraryGame &g, const core::online::CommunitySnapshot &c, uint32_t accent, float top,
                    float bottom) {
    const auto &pal = ui.theme.pal;
    const std::string &id = g.entry.game_id;
    const float height = bottom - top;
    const uint32_t bg = pal.background & 0x00FFFFFFu;
    if (const Picture hero = art_.Get(id, ArtKind::Hero)) {
        ui.Image(hero.id, hero.w, hero.h, 0, top, ui.W(), bottom);
        ui.RectSweep(0, top, ui.W(), bottom, bg | 0xA0000000u, bg | 0x26000000u); // across the page, the logo's side darker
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
    const auto hero_chip = [&](const std::string &text, uint32_t dot) {
        cards::Chip chip;
        chip.text = text;
        chip.fill = 0x99000000u;
        chip.fg = 0xFFFFFFFF;
        chip.dot = dot;
        chip.height = 50;
        chip.em = 24;
        chip.weight = kit::Weight::Bold;
        return chip;
    };
    float x1 = ui.W() - x;
    if (c.lobbies && c.lobbies->online > 0) {
        const cards::Chip live = hero_chip(Fill(text_, "game.hero.playing", {{"count", std::to_string(c.lobbies->online)}}), pal.good);
        x1 -= cards::ChipWidth(ui, live);
        cards::DrawChip(ui, live, x1, logo_bottom - 50);
        x1 -= 16;
    }
    if (g.facts.game->infinity.stage == core::games::GameStage::Beta) { // its online is still being made: said where it is played
        const cards::Chip beta = hero_chip(Fill(text_, "game.stage.beta.hero"), pal.warn);
        x1 -= cards::ChipWidth(ui, beta);
        cards::DrawChip(ui, beta, x1, logo_bottom - 50);
        x1 -= 16;
    }
    if (games_.CrossPlay(id)) { // a stop, so that a controller gets to what it means too
        const cards::Chip cross = hero_chip(Fill(text_, "game.crossplay"), pal.accent);
        const kit::Rect at{x1 - cards::ChipWidth(ui, cross), logo_bottom - 50, x1, logo_bottom};
        const kit::Reply reply = ui.Stop("game.crossplay", at, kit::kStopInert);
        if (reply.focused) ui.FocusRing(at.x0, at.y0, at.x1, at.y1, 25, 0, 4);
        cards::DrawChip(ui, cross, at.x0, at.y0);
        if (reply.focused || reply.hovered) ui.ShowMarkTip(Fill(text_, "game.crossplay.tip"), at, false);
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
    TakeDrive(ui, g);
    const core::drive::DriveSnapshot drive = drive_.Snapshot();
    const bool fetching = drive_wanted_ == id && (drive.phase == core::drive::DriveSnapshot::Phase::Checking || drive.phase == core::drive::DriveSnapshot::Phase::Downloading ||
                                                  drive.phase == core::drive::DriveSnapshot::Phase::Unpacking);
    const float h = 140, cy = y + h / 2;
    const kit::Rect band{x0, y, x1, y + h};
    ui.RectFill(band.x0, band.y0, band.x1, band.y1, WithAlpha(pal.surface_alt, 0.9f), 26);
    ui.RectLine(band.x0, band.y0, band.x1, band.y1, WithAlpha(pal.rule, 0.9f), 26, 1.5f);

    // the main button
    enum class Main { Play, Setup, Stop, Cancel } main = playing ? Main::Stop : (setting_up && mine) || fetching ? Main::Cancel : ready ? Main::Play : Main::Setup;
    const bool enabled = main != Main::Setup || (!setting_up && plan.blocker.empty());
    std::string icon = "fill.play", label = Fill(text_, "game.play");
    uint32_t fill = accent;
    if (main == Main::Setup) icon = "download", label = Fill(text_, g.facts.installed && !plan.swap ? "game.setup.update" : "game.setup");
    if (main == Main::Stop) icon = "stop", label = Fill(text_, "game.stop"), fill = pal.bad;
    if (main == Main::Cancel) icon = "close", label = Fill(text_, "setup.cancel"), fill = Mix(pal.surface_alt, pal.text, 0.12f);
    const uint32_t fg = cards::OnColour(fill);
    // Play's caret: the other way to start it, the recomp's own front end (Play goes past it, straight into the game)
    const bool caret = main == Main::Play && g.facts.HasFrontEnd();
    const float caret_w = caret ? 86.0f : 0.0f;
    const float bw = std::max(340.0f, ui.TextWidth(kit::Weight::ExtraBold, 36, label) + 150) + caret_w, bh = 100;
    const kit::Rect whole{x0 + 20, cy - bh / 2, x0 + 20 + bw, cy + bh / 2};
    const kit::Rect b{whole.x0, whole.y0, whole.x1 - caret_w, whole.y1};
    const kit::Rect cr{b.x1, whole.y0, whole.x1, whole.y1};
    const kit::Reply r = ui.Stop("game.main", b, kit::kStopDefault | (enabled ? 0u : kit::kStopInert));
    const kit::Reply more = caret ? ui.Stop("game.main.more", cr, 0) : kit::Reply{};
    if (r.focused || more.focused) {
        const kit::Rect f = r.focused ? b : cr;
        ui.RectFill(f.x0 - 14, f.y0 - 14, f.x1 + 14, f.y1 + 14, WithAlpha(fill, 0.22f), 30);
        ui.FocusRing(f.x0 - 8, f.y0 - 8, f.x1 + 8, f.y1 + 8, 24, 0, ui.theme.m.ring);
    }
    {
        const float keep = ui.SetAlpha(ui.Alpha() * (enabled ? 1.0f : 0.45f));
        ui.RectGradient(whole.x0, whole.y0, whole.x1, whole.y1, Mix(fill, 0xFFFFFFFF, 0.12f), fill, 18);
        ui.HoverFill("game.main", b.x0, b.y0, b.x1, b.y1, 18);
        if (caret) {
            ui.HoverFill("game.main.more", cr.x0, cr.y0, cr.x1, cr.y1, 18);
            ui.RectFill(cr.x0 - 1, cr.y0 + 18, cr.x0 + 1, cr.y1 - 18, WithAlpha(fg, 0.35f), 0);
            ui.Icon("chevronDown", (cr.x0 + cr.x1) / 2 - 18, cy - 18, 36, fg, 2.8f);
        }
        const float tw = ui.TextWidth(kit::Weight::ExtraBold, 36, label), total = 44 + 18 + tw, ix = (b.x0 + b.x1 - total) / 2;
        if (icon.starts_with("fill.")) ui.IconFill(icon, ix, cy - 22, 44, fg, fill);
        else ui.Icon(icon, ix, cy - 22, 44, fg, 2.6f);
        ui.Text(kit::Weight::ExtraBold, 36, ix + 44 + 18, cy - 36 * kit::kLine / 2, fg, label);
        ui.SetAlpha(keep);
    }
    auto start = [&](bool front_end) {
        error_code_.clear(), error_detail_.clear();
        if (AskSaves(ui, g, front_end ? After::FrontEnd : After::Play)) return;
        // its online needs the privacy policy accepted: asked here, once a run, rather than inside the game
        if (!g.facts.game->infinity.server_game.empty() && !selection_.privacy_asked &&
            consent_.Consent().phase == core::identity::ConsentSnapshot::Phase::Needed) {
            selection_.privacy_asked = true;
            play_after_privacy_ = front_end;
            navigator_.Push("privacy");
            return;
        }
        core::games::LaunchContext context;
        context.big_picture = app_.IsFullscreen() || games_.System().steam_deck;
        context.front_end = front_end;
        context.room = room_;
        std::string error;
        if (!games_.Play(id, context, &error)) Refused(error);
    };
    // before what may ask for the policy in this same frame
    if (play_after_privacy_) { // back from the policy: accepted, the game starts as asked
        const bool front_end = *play_after_privacy_;
        play_after_privacy_.reset();
        if (main == Main::Play && consent_.Consent().phase == core::identity::ConsentSnapshot::Phase::NotNeeded) start(front_end);
    }
    if (const std::string room = std::exchange(joining_, ""); !room.empty()) {
        room_ = room;
        if (main == Main::Play) start(false);
    }
    if (std::exchange(saves_chosen_, false)) { // the saves chosen: on with what was asked
        if (after_saves_ == After::Setup) {
            if (main == Main::Setup && enabled) BeginSetup(ui, g, plan); // the folder chosen may be set up already
        } else if (main == Main::Play) start(after_saves_ == After::FrontEnd);
    }
    if (more.activated) {
        room_.clear();
        kit::ModalSpec modal;
        modal.id = "game.start.modal";
        modal.title = Fill(text_, "game.start.title", {{"game", g.facts.game->Name()}});
        const std::string recomp = g.facts.Manifest().name.empty() ? g.facts.game->Name() : g.facts.Manifest().name;
        modal.choices = {{Fill(text_, "game.start.direct"), Fill(text_, "game.start.direct.caption"), true},
                         {Fill(text_, "game.start.front", {{"recomp", recomp}}), Fill(text_, "game.start.front.caption"), false}};
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
    }
    if (const kit::ModalResult picked = ui.PollModal("game.start.modal"); picked.state == kit::ModalResult::Choice && main == Main::Play)
        start(picked.index == 1);
    if (r.activated && enabled) {
        error_code_.clear(), room_.clear();
        if (main == Main::Play) {
            start(false);
        } else if (main == Main::Stop) {
            games_.StopPlaying();
        } else if (main == Main::Cancel) {
            if (fetching) drive_.Cancel();
            else games_.CancelSetup();
        } else {
            BeginSetup(ui, g, plan);
        }
    }

    // the other actions, at the right
    struct Action {
        const char *id, *icon, *label;
        bool enabled, destructive;
    };
    std::vector<Action> actions = {
        {"game.settings", "settings", "game.settings", g.facts.installed && !playing, false},
        {"game.folders", "folder", "game.folders", !playing && !(setting_up && mine), false},
        {"game.open", "file", "game.open_folder", true, false},
        {"game.remove", "trash", "game.remove", !(setting_up && mine) && !playing, true},
    };
    if (g.facts.game->infinity.online_options) // the online mod's own options (voice, camera...)
        actions.insert(actions.begin(), {"game.online", "globe", "online.button", g.facts.installed && !playing, false});
    const float ib = 78, gap = 14;
    float ix = x1 - 24 - ib;
    const int kActions = static_cast<int>(actions.size());
    const float icons_x0 = x1 - 24 - static_cast<float>(kActions) * ib - static_cast<float>(kActions - 1) * gap;
    std::string named;
    float named_x = 0;
    for (int i = kActions - 1; i >= 0; --i, ix -= ib + gap) {
        const Action &a = actions[static_cast<size_t>(i)];
        const kit::Rect ir{ix, cy - ib / 2, ix + ib, cy + ib / 2};
        const kit::Reply ar = cards::Card(ui, a.id, ir, Mix(pal.surface_alt, pal.text, 0.07f), 0, 18, a.enabled ? 0u : kit::kStopInert);
        const float keep = ui.SetAlpha(ui.Alpha() * (a.enabled ? 1.0f : 0.4f));
        ui.Icon(a.icon, ix + (ib - 40) / 2, cy - 20, 40, a.destructive ? pal.bad : pal.text, 2.2f);
        ui.SetAlpha(keep);
        if (ar.focused || ar.hovered) named = Fill(text_, a.label), named_x = ix + ib / 2;
        if (!ar.activated || !a.enabled) continue;
        if (std::string(a.id) == "game.online") navigator_.Push("onlineoptions");
        else if (std::string(a.id) == "game.settings") navigator_.Push("gamesettings");
        else if (std::string(a.id) == "game.folders") navigator_.Push("gamefolders");
        else if (std::string(a.id) == "game.open") {
            std::error_code ec;
            fs::create_directories(g.facts.install, ec);
            app_.OpenFolder(core::platform::ToUtf8(g.facts.install));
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
    const float sx0 = whole.x1 + 56, sx1 = icons_x0 - 48; // after the caret too
    if (main == Main::Cancel) {
        if (fetching) DriveProgress(ui, drive, sx0, cy, sx1, accent);
        else Progress(ui, setup, sx0, cy, sx1, accent, g.facts.set_up && g.facts.game->infinity.update_minutes > 0);
        return h;
    }
    const auto &facts = g.facts;
    struct Stat {
        std::string label, value;
        uint32_t dot;
        bool busy;
        cards::Chip chip = {}; // beside the value (text "": none)
    };
    std::vector<Stat> stats;
    if (playing) {
        // waiting for a seat on the server (a launch adapter's start), then playing
        const std::string state = play.in_line > 0    ? Fill(text_, "game.seat.line", {{"position", std::to_string(play.in_line)}})
                                  : play.in_line == 0 ? Fill(text_, "game.seat.waiting")
                                                      : Fill(text_, "game.playing");
        stats.push_back({Fill(text_, "game.stat.state"), state, 0, true});
    }
    if (facts.installed && !facts.version.empty()) {
        Stat version{Fill(text_, "game.stat.version"), facts.version, 0, false};
        if (core::games::SupportOf(facts, g.entry) == core::games::RecompSupport::Unknown) {
            version.chip.text = Fill(text_, "game.support.unknown");
            version.chip.fill = WithAlpha(pal.warn, 0.18f), version.chip.fg = pal.warn;
        } else if (!facts.game->infinity.app.empty()) { // what is approved of it, not what its repository has
            if (plan.update && plan.package) version.chip.text = Fill(text_, "game.update.chip", {{"version", core::update::TagVersion(plan.package->tag)}});
            version.chip.fill = WithAlpha(accent, 0.2f), version.chip.fg = Mix(accent, pal.text, 0.3f);
        } else if (const auto latest = (facts.game->infinity.fixed ? NamedRecomp(g) : releases_.Snapshot(core::games::RecompRepo(facts.game->infinity))).release; latest && core::games::IsNewer(*latest, facts)) {
            version.chip.text = Fill(text_, "game.update.chip", {{"version", latest->version}});
            version.chip.fill = WithAlpha(accent, 0.2f), version.chip.fg = Mix(accent, pal.text, 0.3f);
        }
        version.chip.height = 34, version.chip.em = 17, version.chip.weight = kit::Weight::Bold;
        stats.push_back(std::move(version));
    }
    if (const auto &mod = facts.game->infinity.mod) {
        Stat stat{Fill(text_, "game.stat.mod"), mod->name + (facts.mod_version.empty() ? "" : " " + facts.mod_version), 0, false};
        if (plan.mod && facts.mod_installed && !core::games::OwnMod(*mod)) {
            stat.chip.text = Fill(text_, "game.update.chip", {{"version", core::update::TagVersion(plan.mod->tag)}});
            stat.chip.fill = WithAlpha(accent, 0.2f), stat.chip.fg = Mix(accent, pal.text, 0.3f);
            stat.chip.height = 34, stat.chip.em = 17, stat.chip.weight = kit::Weight::Bold;
        } else if (const auto newer = NewerMod(g)) {
            const std::string stage = StageText(*newer);
            stat.chip.text = (stage.empty() ? "" : stage + " · ") + Fill(text_, "game.update.chip", {{"version", newer->version}});
            stat.chip.fill = WithAlpha(stage.empty() ? accent : pal.warn, 0.2f), stat.chip.fg = stage.empty() ? Mix(accent, pal.text, 0.3f) : pal.warn;
            stat.chip.height = 34, stat.chip.em = 17, stat.chip.weight = kit::Weight::Bold;
        }
        stats.push_back(std::move(stat));
    }
    if (const std::string server = view_.ServerInUse(facts.game->infinity); !server.empty())
        stats.push_back({Fill(text_, "game.stat.server"), server, 0, false});
    if (c.lobbies) stats.push_back({Fill(text_, "game.stat.online"), std::to_string(c.lobbies->online), pal.good, false});
    float sx = sx0;
    for (const Stat &s : stats) {
        const float value = ui.TextWidth(kit::Weight::Bold, 28, s.value) + (s.dot || s.busy ? 24 : 0);
        float cw = s.chip.text.empty() ? 0 : cards::ChipWidth(ui, s.chip) + 14;
        if (sx + value + cw > sx1) cw = 0; // no room for it before the icons: its tab says it too
        const float lw = ui.TextWidth(kit::Weight::Bold, 19, s.label), vw = value + cw;
        const float w = std::max(lw, vw);
        if (sx + std::min(w, 160.0f) > sx1) break;
        ui.Text(kit::Weight::Bold, 19, sx, cy - 38, pal.text_faint, s.label);
        float vx = sx;
        if (s.busy) ui.Spinner(vx + 9, cy + 20, 18), vx += 26;
        else if (s.dot) ui.Disc(vx + 6, cy + 20, 6, s.dot), vx += 22;
        ui.TextFit(kit::Weight::Bold, 28, vx, cy - 2, pal.text, s.value, sx1 - vx);
        if (cw > 0) cards::DrawChip(ui, s.chip, vx + ui.TextWidth(kit::Weight::Bold, 28, s.value) + 14, cy + 3);
        sx += w + 64;
    }
    return h;
}

// The setup at work, in the bar: what it does, how far, and its detail (bytes and speed while it downloads).
void GamePage::Progress(kit::Ui &ui, const SetupSnapshot &s, float x0, float cy, float x1, uint32_t accent, bool quick) {
    const auto &pal = ui.theme.pal;
    const std::string percent = std::format("{}%", static_cast<int>(s.overall * 100));
    const float pw = ui.TextWidth(kit::Weight::ExtraBold, 28, percent);
    const char *stage = quick && (s.stage == SetupSnapshot::Stage::Build || s.stage == SetupSnapshot::Stage::None) ? "setup.stage.update" : StageKey(s.stage);
    ui.TextFit(kit::Weight::Bold, 26, x0, cy - 46, pal.text, Fill(text_, stage), x1 - x0 - pw - 20);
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
    if (g.facts.needs_swap) // Recomp Launcher's upstream build: what setting it up for online play does
        note = Fill(text_, "game.note.migrate", {{"repo", g.facts.repo}, {"mod", g.facts.game->infinity.mod ? g.facts.game->infinity.mod->name : ""}}) + " " + note;
    if (!plan.blocker.empty()) note = Fill(text_, "setup.error." + plan.blocker, {{"size", BytesText(g.facts.game->infinity.disk_bytes)}});
    else if (setting_up && !mine) note = Fill(text_, "setup.error.busy");
    if (!error_code_.empty()) {
        const auto known = text_.Find("setup.error." + error_code_);
        note = known ? Fill(text_, "setup.error." + error_code_, {{"detail", error_detail_}}) : error_code_;
    }
    if (const core::games::ModApproval a = games_.Approval(id); a.taken_back) { // on every tab until it is replaced
        const auto &mod = g.facts.game->infinity.mod;
        std::string said = Fill(text_, a.taken_back->paused ? "game.mod.paused" : "game.mod.withdrawn", {{"mod", mod ? mod->name : g.facts.game->Name()}});
        if (!a.taken_back->reason.empty()) said += " " + a.taken_back->reason;
        if (!mod) said += " " + Fill(text_, "setup.error.taken-back"), note = error_code_ == "taken-back" ? "" : note;
        else if (!a.asset) said += " " + Fill(text_, "game.mod.off");
        y += ui.TextWrap(kit::Weight::Regular, type.caption, x0, y, pal.warn, said, w, type.caption_line) + 8;
    }
    const bool bad = !plan.blocker.empty() || !error_code_.empty();
    if (!note.empty()) y += ui.TextWrap(kit::Weight::Regular, type.caption, x0, y, bad ? pal.bad : pal.text_muted, note, w, type.caption_line) + 8;
    if (play.phase == PlaySnapshot::Phase::Failed && play.game_id == id && error_code_.empty()) {
        // why it did not start: a known refusal in the player's words, else what the program said
        const auto known = text_.Find("game.start.error." + play.message);
        const std::string why = known ? Fill(text_, "game.start.error." + play.message) : Fill(text_, "game.start.failed", {{"detail", play.message}});
        y += ui.TextWrap(kit::Weight::Regular, type.caption, x0, y, pal.bad, why, w, type.caption_line) + 8;
    }
    if (play.phase == PlaySnapshot::Phase::Ended && play.game_id == id && play.crashed && g.facts.installed) {
        std::string crash = play.message.empty() ? Fill(text_, "game.crashed", {{"code", std::to_string(play.exit_code)}}) : play.message;
        if (!play.fatal_line.empty()) crash += "\n" + Fill(text_, "game.ended.fatal", {{"line", play.fatal_line}});
        y += ui.TextWrap(kit::Weight::SemiBold, type.caption, x0, y, pal.warn, crash, w, type.caption_line) + 8;
    }
    return y - top;
}

// The tabs, as pills: the one shown filled in the game's colour; moving the focus onto one shows it. Too many for the
// width: smaller text and room first, then without their icons.
float GamePage::Tabs(kit::Ui &ui, const std::vector<TabDef> &tabs, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 66, gap = 12;
    struct Fit {
        float em, pad, icon, badge_em;
    };
    const Fit fits[] = {{28, 30, 34, 18}, {24, 20, 28, 16}, {24, 20, 0, 16}};
    auto width = [&](const Fit &f, const TabDef &t) {
        const float bw = t.soon ? ui.TextWidth(kit::Weight::Bold, f.badge_em, Fill(text_, "game.tab.soon")) + 2 * f.badge_em * 0.65f + 10 : 0;
        return f.pad + (f.icon > 0 ? f.icon + 12 : 0) + ui.TextWidth(kit::Weight::Bold, f.em, Fill(text_, t.label)) + bw + f.pad;
    };
    const Fit *fit = &fits[0];
    for (const Fit &f : fits) {
        fit = &f;
        float total = -gap;
        for (const TabDef &t : tabs) total += width(f, t) + gap;
        if (total <= x1 - x0) break;
    }
    float x = x0;
    ui.BeginGroup("game.tabs");
    for (const TabDef &t : tabs) {
        const std::string label = Fill(text_, t.label);
        const float w = width(*fit, t);
        const bool on = Shown(t);
        const kit::Rect r{x, y, x + w, y + h};
        const kit::Reply reply = cards::Card(ui, "game.tab." + t.key, r, on ? Mix(pal.surface, accent, 0.18f) : 0, on ? WithAlpha(accent, 0.5f) : 0,
                                             h / 2);
        if ((reply.activated || reply.focused) && !on) Show(t);
        float tx = x + fit->pad;
        if (fit->icon > 0) {
            ui.Icon(t.icon, tx, y + (h - fit->icon) / 2, fit->icon, on ? Mix(accent, pal.text, 0.25f) : pal.text_muted, 2.2f);
            tx += fit->icon + 12;
        }
        ui.Text(kit::Weight::Bold, fit->em, tx, y + (h - fit->em * kit::kLine) / 2, on ? pal.text : pal.text_muted, label);
        if (t.soon) { // "coming soon", after the label
            const std::string badge = Fill(text_, "game.tab.soon");
            const float bh = fit->badge_em * 1.75f, bw = ui.TextWidth(kit::Weight::Bold, fit->badge_em, badge) + 2 * fit->badge_em * 0.65f;
            const float bx = x + w - fit->pad - bw, by = y + (h - bh) / 2;
            ui.RectFill(bx, by, bx + bw, by + bh, WithAlpha(accent, on ? 0.95f : 0.75f), bh / 2);
            ui.Text(kit::Weight::Bold, fit->badge_em, bx + fit->badge_em * 0.65f, by + (bh - fit->badge_em * kit::kLine) / 2, cards::OnColour(accent), badge);
        }
        x += w + gap;
    }
    ui.EndGroup();
    ui.RectFill(x0, y + h + 20, x1, y + h + 21.5f, pal.rule);
    return h + 21.5f + 40;
}
// A tab still to come: a card saying so, in the game's colour.
float GamePage::Soon(kit::Ui &ui, const TabDef &t, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 300, cx = (x0 + x1) / 2;
    ui.RectFill(x0, y, x1, y + h, Mix(pal.surface, accent, 0.08f), 26);
    ui.RectLine(x0, y, x1, y + h, WithAlpha(accent, 0.35f), 26, 1.5f);
    ui.Icon(t.icon, cx - 36, y + 48, 72, Mix(accent, pal.text, 0.2f), 2.4f);
    const std::string title = Fill(text_, "game.tab.soon");
    const float tw = ui.TextWidth(kit::Weight::ExtraBold, 40, title);
    ui.Text(kit::Weight::ExtraBold, 40, cx - tw / 2, y + 140, pal.text, title);
    const std::string body = Fill(text_, "game.tab.soon.body", {{"tab", Fill(text_, t.label)}});
    const float bw = std::min(ui.TextWidth(kit::Weight::Regular, 26, body), x1 - x0 - 80);
    ui.TextFit(kit::Weight::Regular, 26, cx - bw / 2, y + 140 + 40 * kit::kLine + 12, pal.text_muted, body, x1 - x0 - 80);
    return h;
}

// What it takes to play (each missing piece fixed from its row) and where its files are, beside the recomp and its
// online mod, each with its version and updates.
float GamePage::Install(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1) {
    const float mid = (x0 + x1) / 2, top = y;
    // the left: what it takes to play, and where its files are
    float left = y;
    left += ui.Section(Fill(text_, "game.overview.ready"), x0, left, mid - 30, 0);
    left += Checklist(ui, g, plan, x0, left, mid - 30);
    left += 30;
    left += Files(ui, g, x0, left, mid - 30);
    // the right: the recomp and its online mod, each with its version and its updates
    float right = y;
    if (const size_t apps = games_.ModsOf(g.entry.game_id).size(); apps > 1 || (apps == 1 && !g.facts.installed)) { // whose it is, before it is there too
        right += ModChoice(ui, g, Busy(g), mid + 30, right, x1);
        right += 30;
    }
    if (g.facts.installed) {
        std::string recomp = Fill(text_, "game.recomp");
        for (const core::games::ModOption &m : games_.ModsOf(g.entry.game_id))
            if (m.in_use) recomp += " · " + m.Recomp();
        right += ui.Section(recomp, mid + 30, right, x1, 0);
        right += Recomp(ui, g, mid + 30, right, x1);
        if (const auto &mod = g.facts.game->infinity.mod) {
            right += 30;
            right += ui.Section(Fill(text_, "game.check.mod") + " · " + mod->name, mid + 30, right, x1, 0);
            right += OnlineMod(ui, g, mid + 30, right, x1);
        }
    }
    return std::max(left, right) - top;
}

// Where its files are: the folder, opening the page of its places.
float GamePage::Files(kit::Ui &ui, const core::games::LibraryGame &g, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 150;
    const kit::Reply r = cards::Card(ui, "game.install.where", kit::Rect{x0, y, x1, y + h}, pal.surface, WithAlpha(pal.rule, 1), 24);
    if (r.activated) navigator_.Push("gamefolders");
    ui.Text(kit::Weight::Bold, 19, x0 + 28, y + 20, pal.text_faint, Fill(text_, "game.install.where"));
    ui.Icon("folder", x0 + 28, y + 64, 40, Mix(g.facts.game->infinity.accent ? g.facts.game->infinity.accent : pal.accent, pal.text, 0.2f), 2.2f);
    ui.TextFit(kit::Weight::Bold, 26, x0 + 86, y + 56, pal.text, core::platform::ToUtf8(g.facts.install.filename()), x1 - x0 - 86 - 76);
    ui.TextFit(kit::Weight::Regular, 20, x0 + 86, y + 96, pal.text_muted, core::platform::ToUtf8(g.facts.install), x1 - x0 - 86 - 76);
    ui.Icon("chevronRight", x1 - 28 - 32, y + (h - 32) / 2, 32, pal.text_faint, 2.4f);
    return h;
}

void GamePage::AutoQueue(const core::games::LibraryGame &g) {
    using Phase = core::update::LatestSnapshot::Phase;
    if (games_.Setup().phase == SetupSnapshot::Phase::Running) return;
    if (games_.Playing().phase == PlaySnapshot::Phase::Running && games_.Playing().game_id == g.entry.game_id) return;
    const auto &profile = g.facts.game->infinity;
    if (const core::update::LatestSnapshot latest = releases_.Snapshot(core::games::RecompRepo(profile)); latest.phase == Phase::Known && latest.release)
        if (const auto asset = core::games::AutoUpdate(g.facts, g.entry, core::games::CurrentHost(games_.System()), *latest.release))
            games_.ChooseRelease(g.entry.game_id, *asset, core::games::ChosenBy::Launcher);
    if (profile.mod && !profile.mod->asset.repo.empty())
        if (const core::update::LatestSnapshot latest = releases_.Snapshot(profile.mod->asset.repo); latest.phase == Phase::Known && latest.release)
            if (const auto asset = core::games::AutoModUpdate(g.facts, *latest.release)) games_.ChooseModRelease(g.entry.game_id, *asset, core::games::ChosenBy::Launcher);
}

std::optional<core::update::Release> GamePage::NewerMod(const core::games::LibraryGame &g) const {
    const auto &mod = g.facts.game->infinity.mod;
    if (!mod || !core::games::OwnMod(*mod) || !g.facts.mod_installed) return std::nullopt;
    const std::string &repo = mod->asset.repo, &have = g.facts.mod_version.empty() ? mod->version : g.facts.mod_version;
    const auto offered = core::update::OfferedRelease(releases_.Snapshot(repo), releases_.ListSnapshot(repo), g.entry.pre_releases);
    if (!offered || have.empty() || core::update::CompareVersions(offered->version, have) <= 0) return std::nullopt;
    return offered;
}

core::games::ChosenBy GamePage::ByPlayer(const std::string &version, const std::string &repo) const {
    return core::games::Holds(version, releases_.Snapshot(repo).release) ? core::games::ChosenBy::PlayerHeld : core::games::ChosenBy::Player;
}

std::string GamePage::StageText(const core::update::Release &release) const {
    if (!release.prerelease) return {};
    const core::update::Stage stage = core::update::StageOf(release.tag);
    return Fill(text_, stage == core::update::Stage::Alpha  ? "game.versions.alpha"
                       : stage == core::update::Stage::Beta ? "game.versions.beta"
                                                            : "game.versions.pre");
}

bool GamePage::Busy(const core::games::LibraryGame &g) const {
    return games_.Setup().phase == SetupSnapshot::Phase::Running ||
           (games_.Playing().phase == PlaySnapshot::Phase::Running && games_.Playing().game_id == g.entry.game_id);
}

// The recomp or mod the game is played with, whose it is, and the others there are for it, if any.
float GamePage::ModChoice(kit::Ui &ui, const core::games::LibraryGame &g, bool busy, float x0, float y, float x1) {
    const std::vector<core::games::ModOption> &mods = games_.ModsOf(g.entry.game_id);
    kit::RowSpec row;
    row.id = "game.mod.choose";
    for (const core::games::ModOption &m : mods)
        if (m.in_use) row.label = m.Title(), row.subtitle = ModWhose(text_, m);
    row.icon = "friends";
    row.kind = kit::RowKind::Value;
    row.stop = mods.size() > 1;
    if (row.stop) row.value = Fill(text_, "game.mod.choose");
    row.enabled = !busy && app_.CanReload(); // the page comes again with the other one
    const float top = y;
    y += ui.Section(Fill(text_, "game.mod.choose.section"), x0, y, x1, 0);
    const kit::Reply r = ui.Row(row, x0, y, x1);
    if (row.stop && r.activated && row.enabled) ui.OpenModal(ModPicker(text_, "game.mod.choose", g.facts.game->Name(), Fill(text_, "game.mod.choose.body"), mods));
    return y + r.h - top;
}

// What Infinity's list has of the online mod, or of the recomp when that is the app, whatever its repository has meanwhile.
float GamePage::Approved(kit::Ui &ui, const core::games::LibraryGame &g, Part part, bool busy, float x0, float y, float x1) {
    using Phase = core::update::AskPhase;
    const auto &pal = ui.theme.pal;
    const bool whole = part == Part::Recomp;
    const core::games::InfinityProfile &profile = g.facts.game->infinity;
    const core::games::ModApproval a = games_.Approval(g.entry.game_id);
    const std::string &has = whole ? g.entry.package_sha256 : g.facts.mod_sha256;
    const bool have = a.asset && (whole ? g.facts.installed : g.facts.mod_installed) && has == a.asset->sha256;
    const std::string version = a.asset ? core::update::TagVersion(a.asset->tag) : std::string();
    kit::RowSpec update;
    update.id = whole ? "game.recomp.update" : "game.mod.update";
    update.label = Fill(text_, "game.update.title");
    update.subtitle = a.asset ? a.asset->repo : RepoOf(g, part);
    update.icon = "refresh";
    update.kind = kit::RowKind::Value;
    update.enabled = !busy;
    if (a.phase == Phase::Checking) update.value = Fill(text_, "game.update.checking"), update.busy = true, update.value_colour = pal.text_muted;
    else if (have) update.value = Fill(text_, "game.update.latest"), update.value_colour = pal.good;
    else if (a.asset) update.value = Fill(text_, "game.update.install", {{"version", version}});
    else if (a.phase == Phase::Failed) update.value = Fill(text_, "game.update.failed"), update.value_colour = pal.warn;
    else update.value = Fill(text_, "game.update.check");
    if (a.phase == Phase::Known && !a.asset && has.empty()) update.captions.push_back({Fill(text_, whole ? "setup.error.not-approved" : "game.mod.none"), pal.text_muted});
    if (whole && g.entry.held) update.captions.push_back({Fill(text_, "game.update.held"), pal.text_muted});
    const kit::Reply r = ui.Row(update, x0, y, x1);
    if (r.activated && update.enabled && a.phase != Phase::Checking) {
        if (a.asset && !have && whole) {
            core::update::Release approved;
            approved.tag = a.asset->tag, approved.version = version;
            Offer(ui, g, approved, a.asset);
        } else if (a.asset && !have) {
            mod_offered_ = a.asset;
            mod_offered_page_ = "https://github.com/" + a.asset->repo + "/releases/tag/" + a.asset->tag;
            mod_offered_version_ = version;
            kit::ModalSpec modal;
            modal.id = "game.mod.update";
            modal.title = Fill(text_, "game.update.modal.title", {{"game", profile.mod->name}, {"version", version}});
            modal.paras.push_back({Fill(text_, "game.mod.modal.body"), kit::ModalPara::Plain});
            AskInstall(ui, std::move(modal), true);
        } else {
            games_.AskApproved(true);
        }
    }
    return r.h;
}

// The online mod: the version installed and its updates, the latest release of its repository (checked against
// GitHub's SHA-256), installed alone when the player says so.
float GamePage::OnlineMod(kit::Ui &ui, const core::games::LibraryGame &g, float x0, float y, float x1) {
    using Phase = core::update::LatestSnapshot::Phase;
    const auto &pal = ui.theme.pal;
    const float top = y;
    const core::games::ModSpec &mod = *g.facts.game->infinity.mod;
    const bool busy = Busy(g);

    kit::RowSpec version;
    version.id = "game.mod.version";
    version.label = Fill(text_, "game.recomp.version");
    version.kind = kit::RowKind::Value;
    version.stop = false;
    version.icon = "package";
    version.value = !g.facts.mod_installed ? Fill(text_, "game.check.mod.missing")
                    : g.facts.mod_version.empty() ? Fill(text_, "game.recomp.untold") : g.facts.mod_version;
    version.value_colour = g.facts.mod_installed ? pal.text_muted : pal.warn;
    if (g.facts.mod_held) version.captions.push_back({Fill(text_, "game.update.held"), pal.text_muted});
    if (const auto &mods = games_.ModsOf(g.entry.game_id); mods.size() == 1) version.subtitle = ModBy(text_, mods.front()); // of several, the choice says whose
    y += ui.Row(version, x0, y, x1).h;
    if (!core::games::OwnMod(mod)) return y - top + Approved(ui, g, Part::Mod, busy, x0, y, x1);

    const core::update::LatestSnapshot latest = releases_.Snapshot(mod.asset.repo);
    const std::optional<core::update::Release> newer = NewerMod(g);
    const std::optional<core::games::ReleaseAsset> asset = newer ? core::games::ModUpdateAsset(mod, *newer) : std::nullopt;
    kit::RowSpec update;
    update.id = "game.mod.update";
    update.label = Fill(text_, "game.update.title");
    update.subtitle = mod.asset.repo;
    update.icon = "refresh";
    update.kind = kit::RowKind::Value;
    update.enabled = !busy && g.facts.mod_installed;
    if (latest.phase == Phase::Checking) update.value = Fill(text_, "game.update.checking"), update.busy = true, update.value_colour = pal.text_muted;
    else if (latest.phase == Phase::Failed) update.value = Fill(text_, "game.update.check"), update.captions.push_back({Fill(text_, "game.update.offline"), pal.warn});
    else if (newer) {
        update.value = Fill(text_, asset ? "game.update.install" : "game.update.nofile", {{"version", newer->version}});
        if (const std::string stage = StageText(*newer); !stage.empty()) update.value += " · " + stage, update.value_colour = pal.warn;
    }
    else if (latest.phase == Phase::Known) update.value = Fill(text_, "game.update.latest"), update.value_colour = pal.good;
    else update.value = Fill(text_, "game.update.check");
    if (const kit::Reply r = ui.Row(update, x0, y, x1); y += r.h, r.activated && update.enabled) {
        if (newer) {
            OfferMod(ui, g, *newer);
        } else if (latest.phase != Phase::Checking) { // the player asks: GitHub again
            releases_.Ask(mod.asset.repo, true);
            if (g.entry.pre_releases) releases_.AskList(mod.asset.repo, true);
        }
    }
    y += VersionsRow(ui, g, Part::Mod, busy || !g.facts.mod_installed, x0, y, x1);

    kit::RowSpec pre;
    pre.id = "game.mod.pre";
    pre.label = Fill(text_, "game.mod.pre");
    pre.captions.push_back({Fill(text_, "game.mod.pre.caption"), pal.text_muted});
    pre.icon = "flag";
    bool offered = g.entry.pre_releases;
    if (const kit::Reply r = ui.ToggleRow(pre, &offered, x0, y, x1); y += r.h, r.changed) {
        games_.OfferPreReleases(g.entry.game_id, offered);
        if (offered) releases_.AskList(mod.asset.repo);
    }
    return y - top;
}

// The version of the recomp that the game's app names, as an answer about the latest one.
core::update::LatestSnapshot GamePage::NamedRecomp(const core::games::LibraryGame &g) const {
    core::update::LatestSnapshot out;
    out.phase = games_.Approval(g.entry.game_id).phase;
    const core::games::InfinityProfile &profile = g.facts.game->infinity;
    if (const auto *package = core::games::ChoosePackage(profile, core::games::CurrentHost(games_.System()), nullptr)) {
        core::update::Release &named = out.release.emplace();
        named.version = profile.version, named.tag = package->tag;
    }
    return out;
}

// Which build of the recomp the folder holds, whether Infinity vouches for it with its online mod, and its updates: the
// latest release of its repository, installed (checked against GitHub's SHA-256) when the player says so. Any build
// plays; one Infinity has not pinned is marked, not refused.
float GamePage::Recomp(kit::Ui &ui, const core::games::LibraryGame &g, float x0, float y, float x1) {
    using core::games::RecompSupport;
    using Phase = core::update::LatestSnapshot::Phase;
    const auto &pal = ui.theme.pal;
    const float top = y;
    const auto &facts = g.facts;
    const auto &profile = facts.game->infinity;
    const std::string repo = core::games::RecompRepo(profile);
    const core::games::HostFacts host = core::games::CurrentHost(games_.System());
    const bool busy = Busy(g);

    kit::RowSpec version;
    version.id = "game.recomp.version";
    version.label = Fill(text_, "game.recomp.version");
    version.kind = kit::RowKind::Value;
    version.stop = false;
    version.icon = "program";
    const RecompSupport support = core::games::SupportOf(facts, g.entry);
    const std::string shown = facts.version.empty() ? Fill(text_, "game.recomp.untold") : facts.version;
    version.value = shown;
    version.value_colour = pal.text_muted;
    if (support == RecompSupport::Supported) version.value += " · " + Fill(text_, "game.support.ok"), version.value_colour = pal.good;
    if (support == RecompSupport::Unknown) {
        version.value += " · " + Fill(text_, "game.support.unknown"), version.value_colour = pal.warn;
        version.captions.push_back({Fill(text_, "game.support.unknown.tip", {{"version", profile.version}}), 0});
    }
    if (const auto &mods = games_.ModsOf(g.entry.game_id); !profile.app.empty() && mods.size() == 1) version.subtitle = ModKind(text_, mods.front());
    y += ui.Row(version, x0, y, x1).h;

    if (!profile.app.empty()) {
        y += Approved(ui, g, Part::Recomp, busy, x0, y, x1);
        y += VersionsRow(ui, g, Part::Recomp, busy, x0, y, x1);
        return y - top + Rebuild(ui, g, busy, x0, y, x1);
    }
    // what a mod's app was approved with is the version there is, whatever the recomp's repository has meanwhile
    const core::update::LatestSnapshot latest = profile.fixed ? NamedRecomp(g) : releases_.Snapshot(repo);
    const bool newer = latest.phase == Phase::Known && latest.release && core::games::IsNewer(*latest.release, facts);
    std::optional<core::games::ReleaseAsset> asset;
    if (const auto *named = profile.fixed ? core::games::ChoosePackage(profile, host, nullptr) : nullptr; named && newer) asset = *named;
    else if (newer) asset = core::games::UpdateAsset(profile, host, *latest.release);
    kit::RowSpec update;
    update.id = "game.recomp.update";
    update.label = Fill(text_, "game.update.title");
    update.subtitle = repo;
    update.icon = "refresh";
    update.kind = kit::RowKind::Value;
    update.enabled = !busy;
    if (latest.phase == Phase::Checking) update.value = Fill(text_, "game.update.checking"), update.busy = true, update.value_colour = pal.text_muted;
    else if (latest.phase == Phase::Failed) update.value = Fill(text_, "game.update.check"), update.captions.push_back({Fill(text_, "game.update.offline"), pal.warn});
    else if (newer) update.value = Fill(text_, asset ? "game.update.install" : "game.update.nofile", {{"version", latest.release->version}});
    else if (latest.phase == Phase::Known) update.value = Fill(text_, "game.update.latest"), update.value_colour = pal.good;
    else update.value = Fill(text_, "game.update.check");
    if (g.entry.held && core::games::OwnRecomp(facts)) update.captions.push_back({Fill(text_, "game.update.held"), pal.text_muted});
    if (const kit::Reply r = ui.Row(update, x0, y, x1); y += r.h, r.activated && !busy) {
        if (newer) Offer(ui, g, *latest.release, asset);
        else if (latest.phase != Phase::Checking && profile.fixed) games_.AskApproved(true);
        else if (latest.phase != Phase::Checking) releases_.Ask(repo, true); // the player asks: GitHub again
    }

    y += VersionsRow(ui, g, Part::Recomp, busy, x0, y, x1);
    y += Rebuild(ui, g, busy, x0, y, x1);

    // another build: the one Infinity supports, back
    if (support == RecompSupport::Unknown)
        if (const core::games::ReleaseAsset *pinned = core::games::ChoosePackage(profile, host, nullptr)) {
            kit::RowSpec back;
            back.id = "game.recomp.pinned";
            back.label = Fill(text_, "game.update.pinned", {{"version", profile.version}});
            back.icon = "shield";
            back.kind = kit::RowKind::Chevron;
            back.enabled = !busy;
            if (const kit::Reply r = ui.Row(back, x0, y, x1); y += r.h, r.activated && !busy) {
                core::update::Release supported;
                supported.tag = pinned->tag, supported.version = profile.version;
                Offer(ui, g, supported, *pinned);
            }
        }
    return y - top;
}

// Its setup again (a recomp that builds the game from the player's files): the files picked anew.
float GamePage::Rebuild(kit::Ui &ui, const core::games::LibraryGame &g, bool busy, float x0, float y, float x1) {
    const auto &facts = g.facts;
    if (!facts.Manifest().prepare) return 0;
    kit::RowSpec again;
    again.id = "game.rebuild";
    again.label = Fill(text_, "game.rebuild");
    again.subtitle = Fill(text_, "game.rebuild.caption");
    again.icon = "settings";
    again.kind = kit::RowKind::Chevron;
    again.enabled = !busy;
    const kit::Reply r = ui.Row(again, x0, y, x1);
    if (r.activated && !busy) {
        std::string files;
        for (const core::games::ManifestInput &in : facts.Manifest().inputs)
            if (!in.label.empty()) files += "\n• " + in.label;
        kit::ModalSpec modal;
        modal.id = "game.rebuild";
        modal.title = Fill(text_, "game.rebuild.title", {{"game", facts.game->Name()}});
        modal.paras.push_back({Fill(text_, "game.rebuild.body") + files, kit::ModalPara::Plain});
        kit::ModalAction choose;
        choose.label = Fill(text_, "game.rebuild.choose");
        choose.kind = kit::ButtonKind::Primary;
        modal.actions = {choose};
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
    }
    return r.h;
}

std::string GamePage::RepoOf(const core::games::LibraryGame &g, Part part) const {
    const auto &profile = g.facts.game->infinity;
    return part == Part::Recomp ? core::games::RecompRepo(profile) : profile.mod ? profile.mod->asset.repo : std::string();
}

// Any release of the recomp or of its online mod: the player picks the version (asked when the row is pressed, shown
// once known).
float GamePage::VersionsRow(kit::Ui &ui, const core::games::LibraryGame &g, Part part, bool busy, float x0, float y, float x1) {
    using Phase = core::update::AskPhase;
    const auto &pal = ui.theme.pal;
    const std::string repo = RepoOf(g, part);
    const core::update::ReleaseListSnapshot list = releases_.ListSnapshot(repo);
    if (versions_wanted_ == g.entry.game_id && versions_part_ == part && list.phase != Phase::Checking) {
        versions_wanted_.clear();
        if (list.phase == Phase::Known) Versions(ui, g, part, list.releases);
    }
    kit::RowSpec others;
    others.id = part == Part::Recomp ? "game.recomp.versions" : "game.mod.versions";
    others.label = Fill(text_, "game.versions");
    others.icon = "clock";
    others.kind = kit::RowKind::Value;
    others.enabled = !busy;
    if (list.phase == Phase::Checking) others.value = Fill(text_, "game.update.checking"), others.busy = true, others.value_colour = pal.text_muted;
    else if (list.phase == Phase::Failed) others.value = Fill(text_, "game.update.failed"), others.value_colour = pal.warn;
    else others.value = Fill(text_, "game.versions.value");
    const kit::Reply r = ui.Row(others, x0, y, x1);
    if (r.activated && !busy && list.phase != Phase::Checking) {
        versions_wanted_ = g.entry.game_id, versions_part_ = part;
        releases_.AskList(repo, list.phase == Phase::Failed); // refused before: GitHub again
    }
    return r.h + TypedRow(ui, g, part, busy, x0, y + r.h, x1);
}

// A version the player types: found on GitHub's pages (its API, whose limit may be spent, is not asked) and offered as
// one picked from the list is; one that is not released is said.
float GamePage::TypedRow(kit::Ui &ui, const core::games::LibraryGame &g, Part part, bool busy, float x0, float y, float x1) {
    using Phase = core::update::AskPhase;
    const std::string repo = RepoOf(g, part);
    const core::update::LatestSnapshot found = releases_.TaggedSnapshot(repo);
    if (typed_wanted_ == g.entry.game_id && typed_part_ == part && found.phase != Phase::Checking) {
        typed_wanted_.clear();
        if (found.release && part == Part::Mod) OfferMod(ui, g, *found.release);
        else if (found.release) Offer(ui, g, *found.release, core::games::UpdateAsset(g.facts.game->infinity, core::games::CurrentHost(games_.System()), *found.release));
        else {
            kit::ToastSpec toast;
            toast.title = Fill(text_, "game.versions.typed.none", {{"version", typed_asked_}});
            toast.icon = "warning";
            toast.kind = kit::ToastKind::Warning;
            ui.Toast(toast);
        }
    }
    kit::TextSpec field;
    field.id = part == Part::Recomp ? "game.recomp.typed" : "game.mod.typed";
    field.label = Fill(text_, "game.versions.typed");
    field.title = Fill(text_, "game.versions.typed");
    field.placeholder = part == Part::Recomp ? g.facts.version : g.facts.mod_version;
    field.max_length = 40;
    field.field_width = 240;
    field.enabled = !busy;
    if (found.phase == Phase::Checking && typed_part_ == part) field.captions.push_back({Fill(text_, "game.update.checking"), ui.theme.pal.text_muted});
    else field.captions.push_back({Fill(text_, "game.versions.typed.caption"), 0});
    std::string &text = part == Part::Recomp ? typed_recomp_ : typed_mod_;
    const kit::Reply r = ui.TextRow(field, &text, x0, y, x1);
    if (r.changed && !busy && !text.empty() && found.phase != Phase::Checking) {
        typed_wanted_ = g.entry.game_id, typed_part_ = part, typed_asked_ = text;
        releases_.AskTagged(repo, text);
        text.clear();
    }
    return r.h;
}

// Every release of the recomp's repository (or of its online mod's), newest first: the one installed, the one Infinity
// supports, the pre-releases and the ones without a file for this computer said under each. The one picked is offered as
// an update is. A release of the mod's from before it was one for this recomp has no file of it: left out.
void GamePage::Versions(kit::Ui &ui, const core::games::LibraryGame &g, Part part, const std::vector<core::update::Release> &releases) {
    const auto &profile = g.facts.game->infinity;
    const core::games::HostFacts host = core::games::CurrentHost(games_.System());
    const bool recomp = part == Part::Recomp, own = core::games::OwnRecomp(g.facts);
    const std::string &have = recomp ? g.facts.version : g.facts.mod_version;
    versions_.clear();
    kit::ModalSpec modal;
    modal.id = "game.versions";
    modal.title = recomp ? Fill(text_, "game.versions.title", {{"game", g.facts.game->Name()}}) : Fill(text_, "game.mod.versions.title", {{"mod", profile.mod->name}});
    modal.body = Fill(text_, releases.empty() ? "game.versions.none" : !recomp ? "game.mod.versions.body" : own ? "game.versions.body.own" : "game.versions.body", {{"version", profile.version}});
    for (const core::update::Release &r : releases) {
        if (!recomp && !core::games::ModUpdateAsset(*profile.mod, r)) continue;
        const bool installed = !have.empty() && core::update::CompareVersions(r.version, have) == 0;
        std::string caption;
        auto add = [&](const std::string &said) { caption += (caption.empty() ? "" : " · ") + said; };
        if (installed) add(Fill(text_, "game.versions.installed"));
        if (recomp && !own && core::update::CompareVersions(r.version, profile.version) == 0) add(Fill(text_, "game.support.ok"));
        if (const std::string stage = StageText(r); !stage.empty()) add(stage);
        if (recomp && !core::games::UpdateAsset(profile, host, r)) add(Fill(text_, "game.versions.nofile"));
        modal.choices.push_back({r.version, caption, installed});
        versions_.push_back(r);
    }
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
}

// Asks before a release of the recomp goes over the game's: one Infinity does not pin says so, a pre-release and a
// rebuild are said too.
void GamePage::Offer(kit::Ui &ui, const core::games::LibraryGame &g, const core::update::Release &release,
                     const std::optional<core::games::ReleaseAsset> &asset) {
    const auto &profile = g.facts.game->infinity;
    offered_ = asset;
    offered_page_ = "https://github.com/" + core::games::RecompRepo(profile) + "/releases/tag/" + release.tag;
    offered_version_ = release.version;
    kit::ModalSpec modal;
    modal.id = "game.update";
    modal.title = Fill(text_, "game.update.modal.title", {{"game", g.facts.game->Name()}, {"version", release.version}});
    if (release.prerelease) modal.paras.push_back({Fill(text_, "game.update.modal.pre"), kit::ModalPara::Warning});
    if (release.version != profile.version && !core::games::OwnRecomp(g.facts))
        modal.paras.push_back({Fill(text_, "game.update.modal.unknown", {{"supported", profile.version}}), kit::ModalPara::Warning});
    if (!asset) modal.paras.push_back({Fill(text_, "game.update.modal.nofile"), kit::ModalPara::Plain});
    else if (profile.update_rebuilds) modal.paras.push_back({Fill(text_, "game.update.modal.rebuild"), kit::ModalPara::Plain});
    AskInstall(ui, std::move(modal), asset.has_value());
}

// The same of the online mod: a pre-release and one older than the mod installed are said.
void GamePage::OfferMod(kit::Ui &ui, const core::games::LibraryGame &g, const core::update::Release &release) {
    const core::games::ModSpec &mod = *g.facts.game->infinity.mod;
    mod_offered_ = core::games::ModUpdateAsset(mod, release);
    mod_offered_page_ = "https://github.com/" + mod.asset.repo + "/releases/tag/" + release.tag;
    mod_offered_version_ = release.version;
    kit::ModalSpec modal;
    modal.id = "game.mod.update";
    modal.title = Fill(text_, "game.update.modal.title", {{"game", mod.name}, {"version", release.version}});
    if (release.prerelease) modal.paras.push_back({Fill(text_, "game.update.modal.pre"), kit::ModalPara::Warning});
    if (!g.facts.mod_version.empty() && core::update::CompareVersions(release.version, g.facts.mod_version) < 0)
        modal.paras.push_back({Fill(text_, "game.mod.modal.older"), kit::ModalPara::Warning});
    modal.paras.push_back({Fill(text_, mod_offered_ ? "game.mod.modal.body" : "game.update.modal.nofile"), kit::ModalPara::Plain});
    AskInstall(ui, std::move(modal), mod_offered_.has_value());
}

// The question's buttons: install it (when there is a file to), or see its page on GitHub.
void GamePage::AskInstall(kit::Ui &ui, kit::ModalSpec modal, bool installable) {
    if (installable) {
        kit::ModalAction install;
        install.label = Fill(text_, "game.update.modal.install");
        install.kind = kit::ButtonKind::Primary;
        modal.actions.push_back(install);
    }
    kit::ModalAction page;
    page.label = Fill(text_, "game.update.modal.page");
    modal.actions.push_back(page);
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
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
    if (facts.Manifest().prepare || facts.game->manifest.prepare) // else the recomp builds nothing
        check("build", Fill(text_, "game.check.build"), facts.set_up && !plan.build,
              Fill(text_, rebuild ? "game.check.build.mod" : facts.set_up ? "game.check.build.ok" : "game.check.build.missing"));
    // the copy read where it is: the player must keep it there (never looked at here: a share answers late)
    if (g.entry.in_place && !g.entry.copy.empty())
        check("copy", Fill(text_, "game.check.copy"), true,
              CopyName(core::platform::ToUtf8(g.entry.copy.has_filename() ? g.entry.copy.filename() : g.entry.copy.parent_path().filename())));
    if (const auto &mod = facts.game->infinity.mod) {
        std::string value = facts.mod_version.empty() ? Fill(text_, "game.check.mod.missing") : facts.mod_version;
        if (facts.mod_installed && plan.install_mod)
            value = Fill(text_, "game.check.mod.old", {{"have", facts.mod_version.empty() ? "?" : facts.mod_version}, {"want", plan.mod ? core::update::TagVersion(plan.mod->tag) : mod->version}});
        check("mod", Fill(text_, "game.check.mod") + " · " + mod->name, !plan.install_mod && (core::games::OwnMod(*mod) || (facts.mod_installed && !games_.Approval(g.entry.game_id).taken_back)), value);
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
    // an update that builds nothing, or a game that reads the player's copy as it is (Underground 2)
    if (plan.package && (!plan.build || profile.reads_copy)) return Fill(text_, "game.plan.download_only", {{"size", BytesText(plan.package->size)}});
    if (plan.package && plan.update && g.facts.set_up && profile.update_minutes > 0) // an update that builds only the recomp's part
        return Fill(text_, "game.plan.update", {{"size", BytesText(plan.package->size)}, {"minutes", std::to_string(profile.update_minutes)}});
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
    const auto known = text_.Find("setup.error." + s.error_code);
    const bool has_detail = known && known->find("{detail}") != std::string::npos; // it is in the sentence already
    std::string why = known ? Fill(text_, "setup.error." + s.error_code, {{"detail", s.error}}) : s.error;
    if (known && !has_detail && !s.error.empty()) why += "\n" + s.error;
    y += ui.TextWrap(kit::Weight::Regular, type.caption, x0, y, pal.text_muted, why, x1 - x0, type.caption_line) + 20;
    return y - top;
}

void GamePage::BeginSetup(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan) {
    if (AskCommunity(ui, {}) || AskSaves(ui, g, After::Setup)) return;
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
    other_inputs_.clear();
    from_nsp_ = false;
    if (!plan.needs_copy) {
        StartSetup(ui, {}, g.entry.in_place);
        return;
    }
    // the copy used last time, when it is still there: taken as is for a game set up from it (a rebuild), asked about
    // for one whose setup never finished (that copy may be why)
    const fs::path before = LastCopy(g);
    if (!before.empty() && g.facts.set_up) {
        UseLastCopy(ui, g);
        return;
    }
    // the player's file drive first: what it has of the game is downloaded, and only the rest is asked for
    if (const std::string drive = endpoints_.FileDrive(); !std::exchange(skip_drive_, false) && !drive.empty()) {
        core::drive::DriveRequest request;
        request.game_id = g.entry.game_id;
        request.address = drive;
        request.wanted = g.facts.Manifest().inputs;
        if (games_.TakesNsp(g.entry.game_id)) request.nsp_inputs = core::games::NspInputs(*g.facts.game->infinity.nsp_copy);
        request.folder = games_.LibraryFolder() / "File drive" / core::platform::FromUtf8(g.entry.game_id);
        if (drive_.Fetch(std::move(request))) {
            drive_wanted_ = g.entry.game_id;
            return;
        }
    }
    if (!before.empty()) {
        const std::string last = core::platform::ToUtf8(before);
        kit::ModalSpec again;
        again.id = "game.copy.again";
        again.title = Fill(text_, "game.copy.again.title", {{"game", g.facts.game->Name()}});
        again.body = Fill(text_, "game.copy.again.body", {{"path", last}});
        kit::ModalAction use;
        use.label = Fill(text_, "game.copy.again.use");
        use.kind = kit::ButtonKind::Primary;
        kit::ModalAction other;
        other.label = Fill(text_, "game.copy.again.other");
        again.actions = {use, other};
        again.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(again);
        return;
    }
    // first, why: the recomp is downloaded, the game is built from the player's own copy (which nobody can download)
    const core::games::ManifestInput *need = g.facts.Manifest().Input("game");
    kit::ModalSpec modal;
    modal.id = "game.copy.need";
    modal.title = Fill(text_, "game.copy.need.title", {{"game", g.facts.game->Name()}});
    modal.paras.push_back({Fill(text_, "game.copy.need.body", {{"game", g.facts.game->Name()}}), kit::ModalPara::Plain});
    if (games_.TakesNsp(g.entry.game_id))
        modal.paras.push_back({Fill(text_, "game.copy.need.nsp", {{"game", g.facts.game->Name()}}), kit::ModalPara::Warning});
    else if (need && !need->label.empty()) modal.paras.push_back({need->label, kit::ModalPara::Warning});
    kit::ModalAction choose;
    choose.label = Fill(text_, "game.copy.need.choose");
    choose.kind = kit::ButtonKind::Primary;
    modal.actions = {choose};
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
}

// The drive answered the setup that asked it. Its files: the copy (or the game's NSP files) and the others it had, the
// rest asked for as always. Not there, or not downloaded: said, and on with the player's own files.
void GamePage::TakeDrive(kit::Ui &ui, const core::games::LibraryGame &g) {
    using Phase = core::drive::DriveSnapshot::Phase;
    if (drive_wanted_ != g.entry.game_id) return;
    const core::drive::DriveSnapshot s = drive_.Snapshot();
    if (s.phase != Phase::Ready && s.phase != Phase::NotFound && s.phase != Phase::Failed) return;
    drive_wanted_.clear();
    drive_.Clear();
    if (s.phase == Phase::Ready) {
        if (s.nsp) {
            UseNsp();
            other_inputs_[core::games::kNspGame] = s.copy;
        } else {
            from_nsp_ = false;
            other_inputs_.clear(), skipped_inputs_.clear();
            picked_copy_ = core::platform::ToUtf8(s.copy);
            picked_in_place_ = g.facts.game->infinity.in_place.has_value(); // kept in the drive's folder: used where it is when the game can
        }
        for (const auto &[id, path] : s.inputs) other_inputs_[id] = path;
        same_inputs_ = true; // what is known already is taken too; only what is still missing is asked for
        kit::ToastSpec toast;
        toast.title = Fill(text_, "game.drive.ready", {{"count", std::to_string(s.files)}});
        toast.icon = "download";
        ui.Toast(toast);
        AskNextInput(ui, g);
        return;
    }
    if (s.error == "CANCELLED") return;
    kit::ToastSpec toast;
    toast.title = Fill(text_, s.phase == Phase::NotFound ? "game.drive.none" : "game.drive.failed", {{"error", s.error}});
    toast.icon = "warning";
    toast.kind = kit::ToastKind::Warning;
    ui.Toast(toast);
    skip_drive_ = true;
    BeginSetup(ui, g, games_.Plan(g.entry.game_id));
}

// The drive at work, in the bar: asking it, then each file (its name, how many, bytes and speed), then unpacking.
void GamePage::DriveProgress(kit::Ui &ui, const core::drive::DriveSnapshot &s, float x0, float cy, float x1, uint32_t accent) {
    using Phase = core::drive::DriveSnapshot::Phase;
    const auto &pal = ui.theme.pal;
    const double share = s.total ? static_cast<double>(s.received) / static_cast<double>(s.total) : 0;
    const std::string title = s.phase == Phase::Checking   ? Fill(text_, "game.drive.checking")
                              : s.phase == Phase::Unpacking ? Fill(text_, "game.drive.unpacking", {{"name", s.name}})
                                                            : Fill(text_, "game.drive.downloading", {{"file", std::to_string(s.file)}, {"files", std::to_string(s.files)}});
    const std::string percent = s.total && s.phase == Phase::Downloading ? std::format("{}%", static_cast<int>(share * 100)) : std::string();
    const float pw = percent.empty() ? 0 : ui.TextWidth(kit::Weight::ExtraBold, 28, percent);
    ui.TextFit(kit::Weight::Bold, 26, x0, cy - 46, pal.text, title, x1 - x0 - pw - 20);
    if (!percent.empty()) ui.Text(kit::Weight::ExtraBold, 28, x1 - pw, cy - 48, Mix(accent, pal.text, 0.2f), percent);
    ui.RectFill(x0, cy - 6, x1, cy + 6, Mix(pal.surface_alt, pal.text, 0.12f), 6);
    if (s.phase == Phase::Downloading && s.total) {
        const float fill = (x1 - x0) * static_cast<float>(std::clamp(share, 0.0, 1.0));
        if (fill > 0) ui.RectFill(x0, cy - 6, std::max(x0 + 12, x0 + fill), cy + 6, accent, 6);
    } else {
        ui.Spinner(x1 - 12, cy + 30, 16);
    }
    std::string detail = s.name;
    if (s.phase == Phase::Downloading) {
        detail += s.total ? std::format(" · {} / {}", BytesText(s.received), BytesText(s.total)) : std::format(" · {}", BytesText(s.received));
        if (s.bytes_per_second > 0) {
            detail += std::format(" · {}/s", BytesText(static_cast<uint64_t>(s.bytes_per_second)));
            if (s.total > s.received) {
                const auto left = static_cast<uint64_t>(static_cast<double>(s.total - s.received) / s.bytes_per_second);
                detail += " · " + Fill(text_, "game.drive.left", {{"time", left >= 3600 ? std::format("{}h {:02}m", left / 3600, left / 60 % 60) : std::format("{}m {:02}s", left / 60, left % 60)}});
            }
        }
        if (s.retry) detail += " · " + Fill(text_, "game.drive.retry", {{"count", std::to_string(s.retry)}});
    }
    if (!detail.empty()) ui.TextFit(kit::Weight::Regular, 22, x0, cy + 18, pal.text_muted, detail, x1 - x0 - 40);
}

// The copy the last setup was given, while it is still there: a file or a folder, or the game's NSP (with the others).
fs::path GamePage::LastCopy(const core::games::LibraryGame &g) const {
    std::error_code ec;
    if (!g.entry.copy.empty()) return fs::exists(g.entry.copy, ec) ? g.entry.copy : fs::path();
    const auto nsp = g.entry.inputs.find(core::games::kNspGame);
    if (nsp == g.entry.inputs.end() || !games_.TakesNsp(g.entry.game_id)) return {};
    for (const core::games::ManifestInput &in : core::games::NspInputs(*g.facts.game->infinity.nsp_copy))
        if (const auto it = g.entry.inputs.find(in.id); it == g.entry.inputs.end() || !fs::is_regular_file(it->second, ec)) return {};
    return nsp->second;
}

void GamePage::UseLastCopy(kit::Ui &ui, const core::games::LibraryGame &g) {
    UseNsp();
    if (!g.entry.copy.empty()) from_nsp_ = false, picked_copy_ = core::platform::ToUtf8(g.entry.copy), picked_in_place_ = g.entry.in_place;
    same_inputs_ = g.facts.set_up; // one of a setup that never finished may be why it did not: each is offered again
    AskNextInput(ui, g);
}

fs::path GamePage::KnownInput(const core::games::LibraryGame &g, const core::games::ManifestInput &input) const {
    if (const auto it = g.entry.inputs.find(input.id); it != g.entry.inputs.end() && core::games::Fits(input, it->second)) return it->second;
    return input.shared.empty() ? fs::path() : games_.SharedInput(input.shared);
}

// The copy as NSP files: each asked for in turn, like the setup's other files; the setup extracts them.
void GamePage::UseNsp() {
    from_nsp_ = true;
    picked_copy_.clear(), picked_in_place_ = false, same_inputs_ = false;
    other_inputs_.clear(), skipped_inputs_.clear();
}

// What the setup asks for besides the copy: the copy's own NSP files when it comes as them, then the recomp's.
std::vector<core::games::ManifestInput> GamePage::Inputs(const core::games::LibraryGame &g) const {
    std::vector<core::games::ManifestInput> inputs;
    const auto &nsp = g.facts.game->infinity.nsp_copy;
    if (from_nsp_ && nsp)
        for (core::games::ManifestInput &in : core::games::NspInputs(*nsp)) {
            in.label = Fill(text_, in.id + ".title", {{"game", g.facts.game->Name()}, {"version", nsp->update}});
            in.help = Fill(text_, in.id + ".help", {{"game", g.facts.game->Name()}, {"version", nsp->update}});
            inputs.push_back(std::move(in));
        }
    for (const core::games::ManifestInput &in : g.facts.Manifest().inputs)
        if (in.id != "game") inputs.push_back(in);
    return inputs;
}

// Which copy: NSP files, a file or a folder (what the recomp takes), then the picker.
void GamePage::AskForCopy(kit::Ui &ui, const core::games::LibraryGame &g) {
    const core::games::ManifestInput *input = g.facts.Manifest().Input("game");
    const bool file = input && input->file;
    const bool folder = !input || input->folder || !input->file;
    const bool nsp = games_.TakesNsp(g.entry.game_id);
    from_nsp_ = false;
    copy_kinds_.clear();
    if (nsp) copy_kinds_.push_back(CopyKind::Nsp);
    if (file) copy_kinds_.push_back(CopyKind::File);
    if (folder) copy_kinds_.push_back(CopyKind::Folder);
    if (copy_kinds_.size() > 1) { // the player says which they have
        std::string exts;
        if (input)
            for (const std::string &e : input->extensions) exts += (exts.empty() ? "." : ", .") + e;
        kit::ModalSpec modal;
        modal.id = "game.copy.kind";
        modal.title = Fill(text_, "game.copy.kind", {{"game", g.facts.game->Name()}});
        if (input && !nsp) modal.body = input->label;
        if (nsp) modal.choices.push_back({Fill(text_, "game.copy.nsp"), Fill(text_, "game.copy.nsp.hint"), false});
        if (file) modal.choices.push_back({exts.empty() ? Fill(text_, "game.copy.anyfile") : Fill(text_, "game.copy.file", {{"extensions", exts}}), {}, false});
        if (folder && nsp) modal.choices.push_back({Fill(text_, "game.copy.extracted"), Fill(text_, "game.copy.extracted.hint"), false});
        else if (folder) modal.choices.push_back({Fill(text_, "game.copy.folder"), {}, false});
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

// Once each: what the build downloads is under someone else's license, which only the player can accept.
bool GamePage::AskTerms(kit::Ui &ui, const std::string &copy, bool in_place) {
    const core::games::LibraryGame *g = games_.Find(selection_.game_id);
    if (!g) return false;
    for (const core::games::ManifestOption &o : games_.TermsToAccept(selection_.game_id)) {
        if (std::find(declined_terms_.begin(), declined_terms_.end(), o.id) != declined_terms_.end()) continue;
        asking_terms_ = o, terms_copy_ = copy, terms_in_place_ = in_place;
        kit::ModalSpec modal;
        modal.id = "game.terms";
        modal.title = Fill(text_, "game.terms.title", {{"game", g->facts.game->Name()}});
        modal.body = o.label;
        if (!o.note.empty()) modal.paras.push_back({o.note, kit::ModalPara::Plain});
        if (!o.license.empty()) modal.paras.push_back({Fill(text_, "mods.license", {{"license", o.license}}), kit::ModalPara::Plain});
        kit::ModalAction accept;
        accept.label = Fill(text_, "game.terms.accept");
        accept.kind = kit::ButtonKind::Primary;
        modal.actions.push_back(accept);
        if (!o.license_url.empty()) {
            kit::ModalAction read;
            read.label = Fill(text_, "game.terms.read");
            modal.actions.push_back(read);
        }
        if (!o.required) {
            kit::ModalAction skip;
            skip.label = Fill(text_, "game.input.skip");
            modal.actions.push_back(skip);
        }
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
        return true;
    }
    declined_terms_.clear();
    return false;
}

void GamePage::StartSetup(kit::Ui &ui, const std::string &copy, bool in_place) {
    error_code_.clear(), error_detail_.clear();
    if (AskTerms(ui, copy, in_place)) return;
    std::string error;
    if (!games_.StartSetup(selection_.game_id, core::platform::FromUtf8(copy), other_inputs_, in_place, &error) && !(error == "community" && AskCommunity(ui, {}))) Refused(error);
}

// Once for a community mod, before its setup or (app) before the game goes to it. false: there is nothing to ask.
bool GamePage::AskCommunity(kit::Ui &ui, const std::string &app) {
    asking_community_ = games_.AskCommunity(selection_.game_id, app);
    community_change_ = app, community_anew_ = false;
    if (asking_community_) ui.OpenModal(CommunityModal(text_, "game.community", *asking_community_));
    return asking_community_.has_value();
}

void GamePage::ChangeApp(kit::Ui &ui, const std::string &app) {
    std::string error;
    if (!app_.CanReload()) Refused("busy");
    else if (games_.UseApp(selection_.game_id, app, &error)) app_.RequestReload(kId), selection_.tab = "install"; // the page anew, with that one
    else if (error != "community" || !AskCommunity(ui, app)) Refused(error);
}

void GamePage::Refused(const std::string &error) {
    error_code_ = error;
    if (const core::games::LibraryGame *g = games_.Find(selection_.game_id); g && error == "data-missing")
        error_detail_ = core::platform::ToUtf8(core::games::MissingData(g->facts));
    else if (g && error == "missing")
        if (const auto *input = core::games::MissingInput(g->facts.Manifest(), other_inputs_)) error_detail_ = input->label.empty() ? input->id : input->label;
}

bool GamePage::AskSaves(kit::Ui &ui, const core::games::LibraryGame &g, After after) {
    if (g.facts.saves_places.size() < 2) return false;
    after_saves_ = after;
    saves_asked_.clear();
    kit::ModalSpec modal;
    modal.id = "game.saves";
    modal.title = Fill(text_, "game.data.title");
    modal.body = Fill(text_, "game.data.body", {{"game", g.facts.game->Name()}});
    for (const core::games::SavesPlace &place : g.facts.saves_places) { // the newest first
        const std::string date = FsDateText(place.last_used);
        // the path under it, whole: two of them may differ only at their end
        modal.choices.push_back({date.empty() ? core::platform::ToUtf8(place.data.filename()) : Fill(text_, "game.data.used", {{"date", date}}),
                                 core::platform::ToUtf8(place.data), false});
        saves_asked_.push_back(place.data);
    }
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
    return true;
}

void GamePage::TakeSavesAnswer(kit::Ui &ui) {
    const kit::ModalResult picked = ui.PollModal("game.saves");
    if (picked.state != kit::ModalResult::Choice || picked.index < 0 || static_cast<size_t>(picked.index) >= saves_asked_.size()) return;
    const core::games::LibraryGame *g = games_.Find(selection_.game_id);
    if (!g) return;
    core::games::RecompPaths paths = g->entry.paths;
    paths.data = saves_asked_[static_cast<size_t>(picked.index)];
    std::string error;
    if (games_.SetPaths(selection_.game_id, paths, &error)) saves_chosen_ = true;
    else Refused(error);
}
// A game that can read the copy where it is asks how: copied into its folder, or used from where it is (another disk,
// a network share), which needs it kept there.
void GamePage::CopyChosen(kit::Ui &ui, const core::games::LibraryGame &g, const std::string &copy, std::optional<bool> in_place) {
    picked_copy_ = copy, picked_in_place_ = in_place, same_inputs_ = false;
    other_inputs_.clear(), skipped_inputs_.clear();
    AskNextInput(ui, g);
}

// The next of the setup's files the player has not given nor gone without: what it is, the one given before when there
// is one, chosen or (an optional one) skipped. None left: the setup starts.
void GamePage::AskNextInput(kit::Ui &ui, const core::games::LibraryGame &g) {
    for (const core::games::ManifestInput &input : Inputs(g)) {
        if (other_inputs_.contains(input.id) ||
            std::find(skipped_inputs_.begin(), skipped_inputs_.end(), input.id) != skipped_inputs_.end())
            continue;
        const fs::path known = KnownInput(g, input);
        if (same_inputs_ && !known.empty()) {
            other_inputs_[input.id] = known;
            continue;
        }
        if (same_inputs_ && input.optional && !g.entry.inputs.contains(input.id)) continue; // gone without then too
        asking_input_ = input.id, offered_input_ = known;
        kit::ModalSpec modal;
        modal.id = "game.input";
        modal.title = input.label.empty() ? Fill(text_, "game.input.title", {{"game", g.facts.game->Name()}}) : input.label;
        modal.body = input.help;
        if (input.optional) modal.paras.push_back({Fill(text_, "game.input.optional"), kit::ModalPara::Plain});
        if (!known.empty()) {
            modal.paras.push_back({core::platform::ToUtf8(known), kit::ModalPara::Plain});
            kit::ModalAction use;
            use.label = Fill(text_, "game.copy.again.use");
            use.kind = kit::ButtonKind::Primary;
            modal.actions.push_back(use);
        }
        kit::ModalAction choose;
        choose.label = Fill(text_, known.empty() ? "game.input.choose" : "game.copy.again.other");
        if (known.empty()) choose.kind = kit::ButtonKind::Primary;
        modal.actions.push_back(choose);
        if (input.optional) {
            kit::ModalAction skip;
            skip.label = Fill(text_, "game.input.skip");
            modal.actions.push_back(skip);
        }
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
        return;
    }
    if (picked_in_place_) StartSetup(ui, picked_copy_, *picked_in_place_);
    else ChooseCopyMode(ui, g, picked_copy_);
}

void GamePage::PickInput(const core::games::LibraryGame &g) {
    const std::vector<core::games::ManifestInput> inputs = Inputs(g);
    const auto input = std::find_if(inputs.begin(), inputs.end(), [&](const core::games::ManifestInput &in) { return in.id == asking_input_; });
    if (input == inputs.end()) return;
    const std::string title = input->label.empty() ? Fill(text_, "game.input.title", {{"game", g.facts.game->Name()}}) : input->label;
    if (!input->file) {
        app_.PickFolder("game.input", title);
        return;
    }
    std::string exts;
    for (const std::string &e : input->extensions) exts += (exts.empty() ? "" : ";") + e;
    app_.PickFile("game.input", title, exts);
}

void GamePage::ChooseCopyMode(kit::Ui &ui, const core::games::LibraryGame &g, const std::string &copy) {
    const auto &profile = g.facts.game->infinity;
    if (!profile.in_place) {
        StartSetup(ui, copy, false);
        return;
    }
    if (app_.IsShareCopy(copy)) { // copied here from a share already: the game uses that copy, not one more
        StartSetup(ui, copy, true);
        return;
    }
    picked_copy_ = copy;
    kit::ModalSpec modal;
    modal.title = Fill(text_, "game.copy.mode", {{"game", g.facts.game->Name()}});
    modal.id = "game.copy.mode";
    modal.body = copy;
    modal.choices.push_back({Fill(text_, "game.copy.mode.link"), Fill(text_, "game.copy.mode.link.hint"), false});
    modal.choices.push_back({Fill(text_, "game.copy.mode.copy"),
                             Fill(text_, "game.copy.mode.copy.hint", {{"size", BytesText(profile.disk_bytes)}}), false});
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
}

void GamePage::Modals(kit::Ui &ui, const core::games::LibraryGame &g) {
    if (const auto picked = app_.TakePicked("game.copy"); picked && !picked->empty()) {
        CopyChosen(ui, g, *picked, std::nullopt);
        return;
    }
    if (const auto picked = app_.TakePicked("game.input"); picked && !picked->empty()) {
        other_inputs_[asking_input_] = core::platform::FromUtf8(*picked);
        AskNextInput(ui, g);
        return;
    }
    if (const auto r = ui.PollModal("game.input"); r.state == kit::ModalResult::Action) {
        const int choose = offered_input_.empty() ? 0 : 1; // after "Use it", when a file is offered
        if (r.index < choose) other_inputs_[asking_input_] = offered_input_, AskNextInput(ui, g);
        else if (r.index == choose) PickInput(g);
        else skipped_inputs_.push_back(asking_input_), AskNextInput(ui, g);
    }
    if (const auto r = ui.PollModal("game.terms"); r.state == kit::ModalResult::Action) {
        if (r.index == 0) games_.AcceptTerms(g.entry.game_id, asking_terms_.id);
        else if (r.index == 1 && !asking_terms_.license_url.empty()) app_.OpenUrl(asking_terms_.license_url); // then it is asked again
        else declined_terms_.push_back(asking_terms_.id);
        StartSetup(ui, terms_copy_, terms_in_place_);
        return;
    } else if (r.state == kit::ModalResult::Dismissed) {
        declined_terms_.clear();
    }
    if (const auto r = ui.PollModal("game.copy.mode"); r.state == kit::ModalResult::Choice) StartSetup(ui, picked_copy_, r.index == 0);

    if (const auto r = ui.PollModal("game.copy.kind"); r.state == kit::ModalResult::Choice && r.index >= 0 && static_cast<size_t>(r.index) < copy_kinds_.size()) {
        const CopyKind kind = copy_kinds_[static_cast<size_t>(r.index)];
        if (kind == CopyKind::Nsp) UseNsp(), AskNextInput(ui, g);
        else PickCopy(g, kind == CopyKind::File);
    }
    if (const auto r = ui.PollModal("game.copy.need"); r.state == kit::ModalResult::Action && r.index == 0) AskForCopy(ui, g);
    if (const auto r = ui.PollModal("game.copy.again"); r.state == kit::ModalResult::Action) {
        if (r.index == 0) UseLastCopy(ui, g);
        else AskForCopy(ui, g);
    }
    if (const auto r = ui.PollModal("game.swap"); r.state == kit::ModalResult::Action && r.index == 0) {
        swap_agreed_ = true;
        BeginSetup(ui, g, games_.Plan(g.entry.game_id));
    }
    if (const auto r = ui.PollModal("game.mod.choose"); r.state == kit::ModalResult::Choice) {
        const std::vector<core::games::ModOption> &mods = games_.ModsOf(g.entry.game_id);
        if (r.index >= 0 && static_cast<size_t>(r.index) < mods.size() && !mods[static_cast<size_t>(r.index)].in_use)
            ChangeApp(ui, mods[static_cast<size_t>(r.index)].app);
    }
    if (const auto r = ui.PollModal("game.community"); asking_community_ && r.state == kit::ModalResult::Action) {
        const std::string app = community_change_;
        if (!games_.AgreeToCommunity(*std::exchange(asking_community_, std::nullopt))) Refused("disk");
        else if (!app.empty()) ChangeApp(ui, app);
        else if (community_anew_) AskForCopy(ui, g);
        else BeginSetup(ui, g, games_.Plan(g.entry.game_id));
        return;
    } else if (r.state == kit::ModalResult::Dismissed) {
        if (community_change_.empty()) games_.DeclineCommunity(g.entry.game_id); // what is there plays as it is
    }
    if (const auto r = ui.PollModal("game.versions"); r.state == kit::ModalResult::Choice && r.index >= 0 && static_cast<size_t>(r.index) < versions_.size()) {
        const core::update::Release picked = versions_[static_cast<size_t>(r.index)];
        if (versions_part_ == Part::Mod) OfferMod(ui, g, picked);
        else Offer(ui, g, picked, core::games::UpdateAsset(g.facts.game->infinity, core::games::CurrentHost(games_.System()), picked));
    }
    if (const auto r = ui.PollModal("game.update"); r.state == kit::ModalResult::Action) {
        if (offered_ && r.index == 0) {
            games_.ChooseRelease(g.entry.game_id, *offered_, ByPlayer(offered_version_, RepoOf(g, Part::Recomp)));
            BeginSetup(ui, g, games_.Plan(g.entry.game_id));
        } else {
            app_.OpenUrl(offered_page_);
        }
    }
    if (const auto r = ui.PollModal("game.rebuild"); r.state == kit::ModalResult::Action && r.index == 0) {
        games_.RequestRebuild(g.entry.game_id); // the plan builds; the files are asked for anew, the last ones not assumed
        error_code_.clear(), error_detail_.clear();
        community_anew_ = AskCommunity(ui, {}); // before the files, which are asked for after a yes
        if (!community_anew_) AskForCopy(ui, g);
    }
    if (const auto r = ui.PollModal("game.mod.update"); r.state == kit::ModalResult::Action) {
        if (mod_offered_ && r.index == 0) {
            const bool ours = core::games::OwnMod(*g.facts.game->infinity.mod); // another author's: whatever is approved next follows
            games_.ChooseModRelease(g.entry.game_id, *mod_offered_, ours ? ByPlayer(mod_offered_version_, RepoOf(g, Part::Mod)) : core::games::ChosenBy::Player);
            BeginSetup(ui, g, games_.Plan(g.entry.game_id));
        } else {
            app_.OpenUrl(mod_offered_page_);
        }
    }
    if (const auto r = ui.PollModal("game.remove.modal"); r.state == kit::ModalResult::Action && r.index == 0) {
        games_.Remove(g.entry.game_id);
        if (games_.Switched({})) app_.RequestReload(); // another recomp of it is there
        navigator_.Pop();
    }
}

} // namespace infinity::ui
