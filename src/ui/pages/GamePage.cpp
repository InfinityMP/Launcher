#include "ui/pages/GamePage.h"

#include <algorithm>
#include <format>
#include <system_error>

#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace fs = std::filesystem;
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

} // namespace

GamePage::GamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art, GameSelection &selection,
                   core::online::IServerDirectory &servers, core::online::IServerChoice &server_choice, core::online::IGameCommunity &community,
                   IRemotePictures &pictures, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), games_(games), art_(art), selection_(selection), servers_(servers), server_choice_(server_choice),
      community_(community), pictures_(pictures), text_(text) {}

float GamePage::Server(kit::Ui &ui, const core::games::LibraryGame &g, bool enabled, float x0, float y, float x1) {
    const auto &game = g.facts.game->infinity;
    if (game.server_game.empty() || !game.mod || !game.mod->online) return 0;
    const std::vector<core::online::ServerListing> servers = servers_.Servers(game.server_game);
    const std::string chosen = server_choice_.Chosen(game.id);
    auto host = [](const std::string &address) {
        const size_t at = address.find("://");
        return at == std::string::npos ? address : address.substr(at + 3);
    };
    auto describe = [&](const core::online::ServerListing &s) {
        std::string text = s.name.empty() ? host(s.address) : s.name;
        if (!s.official && !s.name.empty()) text += " \xC2\xB7 " + host(s.address); // community ones share a name
        if (!s.region.empty()) text += " \xC2\xB7 " + s.region;
        return text + " \xC2\xB7 " + Fill(text_, "game.server.players", {{"count", std::to_string(s.players)}, {"capacity", std::to_string(s.capacity)}});
    };
    const core::online::ServerListing *automatic = core::online::AutomaticServer(servers);
    std::vector<std::string> options{automatic ? Fill(text_, "game.server.auto", {{"server", automatic->name}}) : Fill(text_, "game.server.auto.none")};
    int index = 0;
    for (size_t i = 0; i < servers.size(); ++i) {
        options.push_back(describe(servers[i]));
        if (servers[i].address == chosen) index = static_cast<int>(i) + 1;
    }
    if (!chosen.empty() && index == 0) { // picked before, not listed now: kept, shown as its address
        options.push_back(host(chosen));
        index = static_cast<int>(options.size()) - 1;
    }
    const core::online::ServerListing *in_use = index == 0 ? automatic : index <= static_cast<int>(servers.size()) ? &servers[static_cast<size_t>(index - 1)] : nullptr;
    kit::RowSpec row;
    row.id = "game.server";
    row.icon = "server";
    row.label = Fill(text_, "game.server");
    row.enabled = enabled;
    row.captions.push_back({Fill(text_, "game.server.caption"), 0});
    if (in_use && !in_use->official)
        row.captions.push_back({Fill(text_, "game.server.community", {{"server", host(in_use->address)}}), ui.theme.pal.warn});
    const int before = index;
    const kit::Reply r = ui.ChoiceRow(row, options, &index, x0, y, x1);
    if (r.changed && index != before && index <= static_cast<int>(servers.size()))
        server_choice_.Choose(game.id, index == 0 ? "" : servers[static_cast<size_t>(index - 1)].address);
    return r.h;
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
    const core::games::LibraryGame *g = &game;
    const core::games::SetupPlan plan = games_.Plan(g->entry.game_id);
    const auto &m = ui.theme.m;
    // one page that scrolls, as a store's: the banner, what it takes to play and Play, then the game's community
    const float banner = 380, bottom = ui.H() - m.hint_bar - 12;
    const float off = ui.BeginScroll("game.page", kit::Rect{0, 0, ui.W(), bottom});
    const float y0 = -off;
    Banner(ui, *g, y0, y0 + banner);
    const float mid = ui.W() * 0.55f, x0 = m.margin + 40, x1 = ui.W() - m.margin - 40;
    const float left = Checklist(ui, *g, plan, x0, y0 + banner + 40, mid - 40);
    const float right = Actions(ui, *g, plan, mid + 20, y0 + banner + 40, x1 + 20);
    float y = y0 + banner + 40 + std::max(left, right) + 50;
    y += Community(ui, *g, x0, y, x1);
    ui.EndScroll(y + off + 40);
    Modals(ui, *g);

    std::vector<kit::Hint> hints = {{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}};
    ui.HintBar(hints);
}

float GamePage::Community(kit::Ui &ui, const core::games::LibraryGame &g, float x0, float y, float x1) {
    const std::string &network = g.facts.game->infinity.server_game;
    if (network.empty()) return 0;
    const core::online::CommunitySnapshot c = community_.Snapshot(network);
    const float gap = 60, mid = (x0 + x1) / 2;
    const float left = Board(ui, c, x0, y, mid - gap / 2);
    const float right = LobbyList(ui, c, mid + gap / 2, y, x1);
    return std::max(left, right);
}

float GamePage::Board(kit::Ui &ui, const core::online::CommunitySnapshot &c, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    y += ui.Section(Fill(text_, "game.board"), x0, y, x1, 0);
    if (!c.board) {
        y += ui.Note(Fill(text_, c.loading ? "game.community.loading" : c.error.empty() ? "game.board.none" : "game.community.offline"), x0, y, x1);
        return y - top;
    }
    const core::online::Leaderboard &b = *c.board;
    const bool ranked = b.kind == "ranked";
    auto row = [&](const core::online::BoardRow &r, bool mine) {
        kit::RowSpec s;
        s.id = "game.board." + std::to_string(r.rank) + "." + r.name;
        s.label = "#" + std::to_string(r.rank) + "  " + r.name;
        s.kind = kit::RowKind::Value;
        s.value = ranked ? r.grade + " \xC2\xB7 " + std::to_string(r.points) : Fill(text_, "game.board.vr", {{"vr", std::to_string(r.vr)}});
        if (ranked) s.subtitle = Fill(text_, "game.board.record", {{"wins", std::to_string(r.wins)}, {"losses", std::to_string(r.losses)}});
        else if (r.races >= 0) s.subtitle = Fill(text_, "game.board.races", {{"races", std::to_string(r.races)}});
        s.art.avatar = true;
        s.art.round = true;
        s.art.name = r.name;
        s.art.image = pictures_.Avatar(r.avatar).id;
        if (mine) s.value_colour = pal.accent;
        y += ui.Row(s, x0 - 20, y, x1 + 20).h;
    };
    const bool me_shown = b.me && b.me->rank <= 10;
    for (size_t i = 0; i < b.rows.size() && i < 10; ++i) row(b.rows[i], b.me && b.rows[i].name == b.me->name);
    if (b.me && !me_shown) {
        y += ui.Note(Fill(text_, "game.board.you"), x0, y + 8, x1) + 12;
        row(*b.me, true);
    }
    y += ui.Note(Fill(text_, "game.board.total", {{"count", std::to_string(b.total)}}), x0, y + 10, x1) + 10;
    return y - top;
}

float GamePage::LobbyList(kit::Ui &ui, const core::online::CommunitySnapshot &c, float x0, float y, float x1) {
    const float top = y;
    y += ui.Section(Fill(text_, "game.lobbies"), x0, y, x1, 0);
    if (!c.lobbies) {
        y += ui.Note(Fill(text_, c.loading ? "game.community.loading" : "game.community.offline"), x0, y, x1);
        return y - top;
    }
    const core::online::Lobbies &l = *c.lobbies;
    y += ui.Note(Fill(text_, "game.lobbies.summary", {{"online", std::to_string(l.online)}, {"in", std::to_string(l.in_lobbies)},
                                                     {"searching", std::to_string(l.searching)}}),
                 x0, y, x1) + 10;
    if (l.lobbies.empty()) {
        y += ui.Note(Fill(text_, l.supported ? "game.lobbies.none" : "game.lobbies.unsupported"), x0, y, x1);
        return y - top;
    }
    int n = 0;
    for (const core::online::Lobby &lobby : l.lobbies) {
        if (++n > 12) break;
        kit::RowSpec s;
        s.id = "game.lobby." + std::to_string(n);
        s.label = lobby.kind_name + (lobby.state_name.empty() ? "" : " \xC2\xB7 " + lobby.state_name);
        std::string who;
        for (size_t i = 0; i < lobby.players.size() && i < 4; ++i) who += (i ? ", " : "") + lobby.players[i].name;
        const int more = static_cast<int>(lobby.players.size()) - 4 + lobby.more_players;
        if (more > 0) who += " +" + std::to_string(more);
        s.subtitle = lobby.course.empty() ? who : lobby.course + " \xC2\xB7 " + who;
        s.kind = kit::RowKind::Value;
        s.value = std::to_string(lobby.taken) + "/" + std::to_string(lobby.capacity);
        if (!lobby.players.empty()) {
            s.art.avatar = true;
            s.art.round = true;
            s.art.name = lobby.players.front().name;
            s.art.image = pictures_.Avatar(lobby.players.front().avatar).id;
        } else {
            s.icon = "flag";
        }
        y += ui.Row(s, x0 - 20, y, x1 + 20).h;
    }
    return y - top;
}

void GamePage::Banner(kit::Ui &ui, const core::games::LibraryGame &g, float top, float bottom) {
    const auto &pal = ui.theme.pal;
    const std::string &id = g.entry.game_id;
    const float height = bottom - top;
    if (const Picture hero = art_.Get(id, ArtKind::Hero)) {
        ui.Image(hero.id, hero.w, hero.h, 0, top, ui.W(), bottom);
        // the banner fades into the page, top to bottom
        ui.RectFade(0, top + height * 0.3f, ui.W(), top + height * 0.75f, pal.background & 0x00FFFFFF, (pal.background & 0x00FFFFFF) | 0xC0000000);
        ui.RectFade(0, top + height * 0.75f, ui.W(), bottom + 1, (pal.background & 0x00FFFFFF) | 0xC0000000, pal.background);
    } else {
        ui.RectFill(0, top, ui.W(), bottom, pal.surface);
    }
    const float m = ui.theme.m.margin + 40;
    if (const Picture logo = art_.Get(id, ArtKind::Logo)) {
        const float h = 150, w = std::min(h * logo.w / logo.h, ui.W() * 0.4f);
        ui.Image(logo.id, logo.w, logo.h, m, bottom - h - 30, m + w, bottom - 30);
    } else {
        ui.Text(kit::Weight::ExtraBold, 72, m, bottom - 140, pal.text, g.facts.game->Name());
    }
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
        check("copy", Fill(text_, "game.check.copy"), true, core::platform::ToUtf8(g.entry.copy));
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

float GamePage::Actions(kit::Ui &ui, const core::games::LibraryGame &g, const core::games::SetupPlan &plan, float x0, float y, float x1) {
    const float top = y;
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const std::string &id = g.entry.game_id;
    const SetupSnapshot setup = games_.Setup();
    const PlaySnapshot play = games_.Playing();
    const bool mine = games_.SetupGame() == id;
    const bool setting_up = setup.phase == SetupSnapshot::Phase::Running;
    const bool playing = (play.phase == PlaySnapshot::Phase::Running || play.phase == PlaySnapshot::Phase::Preparing) && play.game_id == id;

    if (setting_up && mine) {
        y += Progress(ui, setup, x0, y, x1) + 28;
    } else if (playing) {
        ui.Spinner(x0 + 22, y + 44, 40);
        ui.Text(kit::Weight::SemiBold, type.heading, x0 + 70, y + 44 - type.heading * kit::kLine / 2, pal.text, Fill(text_, "game.playing"));
        y += 110;
        kit::ButtonSpec stop;
        stop.id = "game.stop";
        stop.label = Fill(text_, "game.stop");
        stop.width = x1 - x0;
        if (ui.Button(stop, x0, y).activated) games_.StopPlaying();
        y += stop.height + 28;
    } else {
        if (mine && (setup.phase == SetupSnapshot::Phase::Failed || setup.phase == SetupSnapshot::Phase::Cancelled))
            y += Failure(ui, setup, x0, y, x1);
        const bool ready = g.ReadyToPlay() && plan.Empty();
        kit::ButtonSpec main;
        main.id = "game.main";
        main.kind = kit::ButtonKind::Primary;
        main.is_default = true;
        main.width = x1 - x0;
        main.height = 104;
        main.em = 36;
        if (ready) {
            main.icon = "play";
            main.label = Fill(text_, "game.play");
        } else {
            main.icon = "download";
            main.label = Fill(text_, g.facts.installed && !plan.swap ? "game.setup.update" : "game.setup");
            main.enabled = !setting_up && plan.blocker.empty();
        }
        if (ui.Button(main, x0, y).activated) {
            error_code_.clear();
            if (ready) {
                core::games::LaunchContext context;
                context.big_picture = app_.IsFullscreen() || games_.System().steam_deck;
                std::string error;
                if (!games_.Play(id, context, &error)) error_code_ = error;
            } else {
                BeginSetup(ui, g, plan);
            }
        }
        y += main.height + 20;
        std::string note = ready ? Fill(text_, "game.ready") : PlanText(g, plan);
        if (!plan.blocker.empty()) note = Fill(text_, "setup.error." + plan.blocker, {{"size", BytesText(g.facts.game->infinity.disk_bytes)}});
        else if (setting_up && !mine) note = Fill(text_, "setup.error.busy");
        if (!error_code_.empty()) {
            const auto known = text_.Find("setup.error." + error_code_);
            note = known ? Fill(text_, "setup.error." + error_code_, {{"detail", error_detail_}}) : error_code_;
        }
        const bool bad = !plan.blocker.empty() || !error_code_.empty();
        y += ui.TextWrap(kit::Weight::Regular, type.caption, x0, y, bad ? pal.bad : pal.text_muted, note, x1 - x0, type.caption_line) + 20;
        if (play.phase == PlaySnapshot::Phase::Ended && play.game_id == id && play.crashed) {
            std::string crash = play.message.empty() ? Fill(text_, "game.crashed", {{"code", std::to_string(play.exit_code)}}) : play.message;
            if (!play.fatal_line.empty()) crash += "\n" + Fill(text_, "game.ended.fatal", {{"line", play.fatal_line}});
            y += ui.TextWrap(kit::Weight::SemiBold, type.caption, x0, y, pal.warn, crash, x1 - x0, type.caption_line) + 20;
        }
    }

    // where it plays online, then what else there is to do with it
    y += Server(ui, g, !playing, x0 - 20, y, x1 + 20);
    kit::RowSpec settings;
    settings.id = "game.settings";
    settings.icon = "settings";
    settings.label = Fill(text_, "game.settings");
    settings.kind = kit::RowKind::Chevron;
    settings.enabled = g.facts.installed && !playing;
    if (ui.ActionRow(settings, x0 - 20, y, x1 + 20).activated && settings.enabled) navigator_.Push("gamesettings");
    y += ui.theme.m.row;
    kit::RowSpec folder;
    folder.id = "game.folder";
    folder.icon = "folder";
    folder.label = Fill(text_, "game.open_folder");
    folder.subtitle = core::platform::ToUtf8(g.facts.install);
    if (ui.ActionRow(folder, x0 - 20, y, x1 + 20).activated) {
        std::error_code ec;
        fs::create_directories(g.facts.install, ec);
        app_.OpenUrl(FileUrl(g.facts.install));
    }
    y += ui.theme.m.row;
    kit::RowSpec remove;
    remove.id = "game.remove";
    remove.icon = "trash";
    remove.label = Fill(text_, "game.remove");
    remove.destructive = true;
    remove.enabled = !(setting_up && mine) && !playing;
    if (ui.ActionRow(remove, x0 - 20, y, x1 + 20).activated && remove.enabled) {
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
    y += ui.theme.m.row;
    return y - top;
}

float GamePage::Progress(kit::Ui &ui, const SetupSnapshot &s, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float top = y;
    ui.Text(kit::Weight::SemiBold, type.heading, x0, y, pal.text, Fill(text_, StageKey(s.stage)));
    const std::string percent = std::format("{}%", static_cast<int>(s.overall * 100));
    const float pw = ui.TextWidth(kit::Weight::SemiBold, type.heading, percent);
    ui.Text(kit::Weight::SemiBold, type.heading, x1 - pw, y, pal.accent, percent);
    y += type.heading * kit::kLine + 16;
    ui.RectFill(x0, y, x1, y + 14, pal.track, 7);
    ui.RectFill(x0, y, x0 + (x1 - x0) * static_cast<float>(std::clamp(s.overall, 0.0, 1.0)), y + 14, pal.accent, 7);
    y += 14 + 18;
    std::string detail = s.label;
    // a setup's own step ("romfs"): its words in the player's language, when the catalog has them
    if (const auto step = text_.Find("setup.step." + s.label); step && !s.label.empty()) detail = std::string(*step);
    if (s.stage == SetupSnapshot::Stage::Download && s.total)
        detail = std::format("{} / {}", BytesText(s.received), BytesText(s.total)) +
                 (s.bytes_per_second > 0 ? std::format(" · {}/s", BytesText(static_cast<uint64_t>(s.bytes_per_second))) : "");
    if (!detail.empty()) ui.TextFit(kit::Weight::Regular, type.caption, x0, y, pal.text_muted, detail, x1 - x0);
    y += type.caption_line + 24;
    kit::ButtonSpec cancel;
    cancel.id = "game.setup.cancel";
    cancel.label = Fill(text_, "setup.cancel");
    cancel.is_default = true;
    if (ui.Button(cancel, x0, y).activated) games_.CancelSetup();
    y += cancel.height;
    return y - top;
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
