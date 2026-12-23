#include "ui/pages/PlayerGamePage.h"

#include <algorithm>
#include <ctime>
#include <utility>
#include <vector>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"
#include "ui/pages/ProfileGamesView.h"

namespace infinity::ui {

using cards::Mix;
using cards::WithAlpha;
using core::online::GameStats;
using core::online::Profile;
using core::online::TrackRecord;

PlayerGamePage::PlayerGamePage(INavigator &navigator, core::online::IPlayerProfiles &profiles, core::games::IGameService &games, IGameArt &art,
                               IRemotePictures &pictures, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), profiles_(profiles), games_(games), art_(art), pictures_(pictures), selection_(selection), text_(text),
      name_(std::exchange(selection.player, {})), game_(std::exchange(selection.stats_game, {})) {}

void PlayerGamePage::Frame(kit::Ui &ui) {
    const core::online::ProfileSnapshot snap = profiles_.Snapshot(name_);
    if (!snap.profile) { // the profile this page was opened from is kept: only while it is asked for again
        ui.Spinner(ui.W() / 2, ui.H() / 2, 56);
        ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}});
        return;
    }
    const Profile &p = *snap.profile;
    GameStats none;
    none.game = game_;
    const auto it = std::find_if(p.stats.begin(), p.stats.end(), [&](const GameStats &s) { return s.game == game_; });
    const GameStats &s = it == p.stats.end() ? none : *it;
    const core::games::GameDescriptor *game = PortalGame(games_, game_);
    const uint32_t accent = game && game->infinity.accent ? game->infinity.accent : ui.theme.pal.accent;

    const auto &m = ui.theme.m;
    const float off = ui.BeginScroll("playergame.page", kit::Rect{0, 0, ui.W(), ui.H() - m.hint_bar});
    const float inset = std::max(m.margin + 8, (ui.W() - 1500) / 2), x0 = inset, x1 = ui.W() - inset;
    float y = 48 - off;
    y += Band(ui, p, s, accent, y, x0, x1) + 36;
    if (s.career) {
        if (!s.career->places.empty()) {
            y += ui.Section(Fill(text_, "game.tab.board"), x0, y, x1, 0) + 14;
            y += Places(ui, *s.career, accent, x0, y, x1) + 24;
        }
        if (!s.career->facts.empty()) {
            y += ui.Section(Fill(text_, "profile.career"), x0, y, x1, 0) + 14;
            y += Facts(ui, *s.career, x0, y, x1) + 24;
        }
    } else if (s.mastery || (game && game->infinity.mastery)) { // a fighting game: the player's fighters
        y += ui.Section(Fill(text_, "game.mastery.fighters"), x0, y, x1, 0) + 14;
        y += Fighters(ui, p, s, accent, x0, y, x1) + 24;
    } else {
        y += ui.Section(Fill(text_, "game.board.tracks"), x0, y, x1, 0) + 14;
        y += Tracks(ui, p, s, x0, y, x1) + 24;
    }
    if (!s.career) { // else asked from the game's server itself: as of now
        const std::string updated = UpdatedHourly(text_, s.at, static_cast<int64_t>(std::time(nullptr)));
        ui.Text(kit::Weight::Regular, 22, (x0 + x1 - ui.TextWidth(kit::Weight::Regular, 22, updated)) / 2, y, ui.theme.pal.text_faint, updated);
        y += 22 * kit::kLine;
    }
    ui.EndScroll(y + off + 60);
    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
}

// The player and the game over its picture, their place and VR under them, and the way to the game's leaderboard.
float PlayerGamePage::Band(kit::Ui &ui, const Profile &p, const GameStats &s, uint32_t accent, float y, float x0, float x1) {
    const auto &pal = ui.theme.pal;
    const core::games::GameDescriptor *game = PortalGame(games_, game_);
    const bool on_home = game && games_.Find(game->Id());
    const float h = 312, pad = 36, face = 108;
    const uint32_t fill = Mix(pal.surface, accent, 0.06f);
    ui.RectFill(x0, y, x1, y + h, fill, 24);
    if (const ui::Picture hero = game ? art_.Get(game->Id(), ArtKind::Hero) : ui::Picture()) {
        const float bx0 = x0 + (x1 - x0) * 0.45f, in = 2.5f; // inside the outline
        ui.Image(hero.id, hero.w, hero.h, bx0, y + in, x1 - in, y + h - in, 24 - in, kit::Luminance(pal.background) < 0.3 ? 0.7f : 0.5f, ImDrawFlags_RoundCornersRight);
        ui.RectSweep(bx0 - 1, y + in, bx0 + (x1 - bx0) * 0.8f, y + h - in, fill, WithAlpha(fill, 0));
    }
    ui.RectLine(x0, y, x1, y + h, WithAlpha(pal.rule, 1), 24, 1.5f);
    kit::Art avatar;
    avatar.avatar = avatar.round = true;
    avatar.name = p.name;
    avatar.image = pictures_.Avatar(p.avatar).id;
    ui.DrawArt(avatar, x0 + pad, y + pad, face);
    const float tx = x0 + pad + face + 28, tw = (x1 - x0) * 0.6f - (tx - x0);
    ui.TextFit(kit::Weight::ExtraBold, 48, tx, y + pad + 2, pal.text, p.name, tw);
    ui.TextFit(kit::Weight::SemiBold, 28, tx, y + pad + 66, Mix(accent, pal.text, 0.35f), game ? game->Name() : s.title, tw);
    kit::ButtonSpec board;
    board.id = "playergame.board";
    board.icon = "trophy";
    board.label = Fill(text_, "game.tab.board");
    board.height = 76;
    board.is_default = true;
    const float by = y + h - pad - board.height, bw = on_home ? ui.ButtonWidth(board) : 0;
    DrawPlace(ui, text_, s, accent, x0 + pad, y + h - pad - 88, x1 - pad - bw - 24);
    if (on_home && ui.Button(board, x1 - pad - bw, by).activated) {
        selection_.game_id = game->Id();
        selection_.tab = "board";
        navigator_.Push("game");
    }
    return h;
}

// Their time on each track they have one on, fastest first, with their place on it when it is known.
float PlayerGamePage::Tracks(kit::Ui &ui, const Profile &p, const GameStats &s, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    if (!s.tracks || s.tracks->empty())
        return ui.Note(s.tracks ? Fill(text_, "profile.tracks.none", {{"name", p.name}}) : Fill(text_, "game.community.offline"), x0, y + 6, x1) + 30;
    const std::vector<TrackRecord> tracks = core::online::FastestFirst(*s.tracks);
    const float top = y, h = 76;
    ui.BeginGroup("playergame.tracks");
    for (size_t i = 0; i < tracks.size(); ++i) {
        const TrackRecord &t = tracks[i];
        cards::Card(ui, "playergame.track." + std::to_string(i), {x0, y, x1, y + h}, pal.surface_alt, 0, 18, kit::kStopInert);
        const float right = x1 - 28;
        auto middle = [&](float em) { return y + (h - em * kit::kLine) / 2; };
        const std::string time = core::online::RaceTime(t.msec);
        const float tw = ui.TextWidth(kit::Weight::ExtraBold, 30, time);
        ui.Text(kit::Weight::ExtraBold, 30, right - tw, middle(30), pal.text, time);
        float edge = right - tw - 32;
        if (t.rank > 0) {
            const std::string place = "#" + std::to_string(t.rank);
            edge -= ui.TextWidth(kit::Weight::Bold, 26, place);
            ui.Text(kit::Weight::Bold, 26, edge, middle(26), pal.text_muted, place);
            edge -= 24;
        }
        ui.TextFit(kit::Weight::Bold, 28, x0 + 28, middle(28), pal.text, t.name, edge - x0 - 28);
        y += h + 10;
    }
    ui.EndGroup();
    return y - top;
}

// Their place on each leaderboard of the game's own server: the board and its period, their number there and the others
// beside it. Boards of a group (a game's tracks) stand under its name.
float PlayerGamePage::Places(kit::Ui &ui, const core::online::Career &c, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y, h = 88;
    std::string group;
    ui.BeginGroup("playergame.places");
    for (size_t i = 0; i < c.places.size(); ++i) {
        const core::online::CareerPlace &p = c.places[i];
        if (p.group != group) {
            group = p.group;
            if (!group.empty()) {
                ui.TextFit(kit::Weight::Bold, 24, x0 + 8, y + 8, pal.text_muted, group, x1 - x0 - 16);
                y += 8 + 24 * kit::kLine + 10;
            }
        }
        cards::Card(ui, "playergame.place." + std::to_string(i), {x0, y, x1, y + h}, pal.surface_alt, 0, 18, kit::kStopInert);
        const float right = x1 - 28;
        const std::string score = cards::Amount(p.value, p.columns.front().time);
        const float sw = ui.TextWidth(kit::Weight::ExtraBold, 30, score);
        ui.Text(kit::Weight::ExtraBold, 30, right - sw, y + (h - 30 * kit::kLine) / 2, pal.text, score);
        const std::string place = "#" + cards::Thousands(p.place), of = " " + Fill(text_, "profile.place.of", {{"count", cards::Thousands(p.of)}});
        const float pw = ui.TextWidth(kit::Weight::Bold, 26, place), ow = ui.TextWidth(kit::Weight::Regular, 22, of);
        const float edge = right - sw - 36 - pw - ow;
        ui.Text(kit::Weight::Bold, 26, edge, y + (h - 26 * kit::kLine) / 2, Mix(accent, pal.text, 0.35f), place);
        ui.Text(kit::Weight::Regular, 22, edge + pw, y + (h - 22 * kit::kLine) / 2 + 2, pal.text_faint, of);
        const float width = edge - 24 - x0 - 28;
        ui.TextFit(kit::Weight::Bold, 28, x0 + 28, y + 13, pal.text, p.title, width);
        std::string under = Fill(text_, "game.board.period." + p.period);
        for (size_t k = 0; k < p.also.size() && k + 1 < p.columns.size(); ++k) {
            const core::online::BoardColumn &column = p.columns[k + 1];
            under += " \xC2\xB7 " + (column.title.empty() ? "" : column.title + " ") + cards::Amount(p.also[k], column.time);
        }
        ui.TextFit(kit::Weight::Regular, 21, x0 + 28, y + 51, pal.text_faint, under, width);
        y += h + 10;
    }
    ui.EndGroup();
    return y - top;
}

// Whatever else the game's server tells of them, in its order: what it is at the left, how much at the right.
float PlayerGamePage::Facts(kit::Ui &ui, const core::online::Career &c, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y, h = 68;
    std::string group;
    ui.BeginGroup("playergame.facts");
    for (size_t i = 0; i < c.facts.size(); ++i) {
        const core::online::CareerFact &f = c.facts[i];
        if (f.group != group) {
            group = f.group;
            if (!group.empty()) {
                ui.TextFit(kit::Weight::Bold, 24, x0 + 8, y + 8, pal.text_muted, group, x1 - x0 - 16);
                y += 8 + 24 * kit::kLine + 10;
            }
        }
        cards::Card(ui, "playergame.fact." + std::to_string(i), {x0, y, x1, y + h}, pal.surface_alt, 0, 18, kit::kStopInert);
        const float half = (x1 - x0) / 2 - 40, right = x1 - 28;
        const std::string value = f.text.empty() ? cards::Amount(f.value, f.time) : f.text;
        const float vw = std::min(ui.TextWidth(kit::Weight::Bold, 28, value), half);
        ui.TextFit(kit::Weight::Bold, 28, right - vw, y + (h - 28 * kit::kLine) / 2, pal.text, value, half);
        ui.TextFit(kit::Weight::SemiBold, 26, x0 + 28, y + (h - 26 * kit::kLine) / 2, pal.text_muted, f.title, half);
        y += h + 10;
    }
    ui.EndGroup();
    return y - top;
}

// Their mastery on each fighter they have points with, the most first: the fighter, their wins of its matches, its
// points and their place on it.
float PlayerGamePage::Fighters(kit::Ui &ui, const Profile &p, const GameStats &s, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    std::vector<core::online::FighterMastery> fighters;
    if (s.mastery)
        for (const auto &f : s.mastery->fighters)
            if (f.points > 0 || f.games > 0) fighters.push_back(f);
    if (fighters.empty()) return ui.Note(Fill(text_, "profile.mastery.none", {{"name", p.name}}), x0, y + 6, x1) + 30;
    const float top = y, h = 96;
    ui.BeginGroup("playergame.fighters");
    for (size_t i = 0; i < fighters.size(); ++i) {
        const core::online::FighterMastery &f = fighters[i];
        cards::Card(ui, "playergame.fighter." + std::to_string(i), {x0, y, x1, y + h}, pal.surface_alt, 0, 18, kit::kStopInert);
        const float right = x1 - 28;
        const std::string points = Fill(text_, "game.mastery.points", {{"points", cards::Thousands(f.points)}});
        const float pw = ui.TextWidth(kit::Weight::ExtraBold, 30, points);
        ui.Text(kit::Weight::ExtraBold, 30, right - pw, y + (h - 30 * kit::kLine) / 2, pal.text, points);
        float edge = right - pw - 32;
        if (f.place > 0) {
            const std::string place = "#" + std::to_string(f.place);
            edge -= ui.TextWidth(kit::Weight::Bold, 26, place);
            ui.Text(kit::Weight::Bold, 26, edge, y + (h - 26 * kit::kLine) / 2, Mix(accent, pal.text, 0.35f), place);
            edge -= 24;
        }
        ui.TextFit(kit::Weight::Bold, 28, x0 + 28, y + 16, pal.text, f.name.empty() ? f.fighter : f.name, edge - x0 - 28);
        const std::string record = Fill(text_, "game.mastery.record", {{"wins", cards::Thousands(f.wins)}, {"games", cards::Thousands(f.games)}});
        ui.TextFit(kit::Weight::Regular, 22, x0 + 28, y + 16 + 28 * kit::kLine + 4, pal.text_muted, record, edge - x0 - 28);
        y += h + 10;
    }
    ui.EndGroup();
    return y - top;
}

} // namespace infinity::ui