#include "ui/pages/GameCommunityView.h"

#include <algorithm>
#include <ctime>
#include <cstdlib>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/ExtrasView.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using cards::Mix;
using cards::WithAlpha;
using core::online::BoardRow;
using core::online::Leaderboard;
using core::online::Lobby;
using core::online::OwnBoard;

namespace {

constexpr uint32_t kGold = 0xFFFFD65A, kSilver = 0xFFDFE3FF, kBronze = 0xFFFFB27A;

std::string Host(const std::string &address) {
    const size_t at = address.find("://");
    return at == std::string::npos ? address : address.substr(at + 3);
}

// a lobby under way: tinted in the game's colour
bool Live(const Lobby &l) { return l.state == "racing" || l.state == "playing" || l.state == "match" || l.state == "in-game"; }

} // namespace

GameCommunityView::GameCommunityView(IRemotePictures &pictures, core::online::IServerDirectory &servers, core::online::IServerChoice &choice,
                                     const core::i18n::ITextCatalog &text)
    : pictures_(pictures), servers_(servers), choice_(choice), text_(text) {}

kit::Art GameCommunityView::Face(const std::string &name, const std::string &avatar) {
    kit::Art art;
    art.avatar = true;
    art.round = true;
    art.name = name;
    art.image = pictures_.Avatar(avatar).id;
    return art;
}

float GameCommunityView::Empty(kit::Ui &ui, const std::string &text, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 150;
    ui.RectFill(x0, y, x1, y + h, WithAlpha(pal.surface_alt, 0.5f), 22);
    ui.RectLine(x0, y, x1, y + h, pal.rule, 22, 1.5f);
    const float tw = std::min(ui.TextWidth(kit::Weight::SemiBold, 28, text), x1 - x0 - 80);
    ui.TextFit(kit::Weight::SemiBold, 28, (x0 + x1 - tw) / 2, y + (h - 28 * kit::kLine) / 2, pal.text_muted, text, x1 - x0 - 80);
    return h;
}

// ---- lobbies

float GameCommunityView::LobbyCard(kit::Ui &ui, const Lobby &lobby, int n, uint32_t accent, float x0, float y, float x1, bool draw) {
    const auto &pal = ui.theme.pal;
    const float pad = 28, top = y;
    const bool live = Live(lobby);
    // the chips first: they say how tall the card is
    std::vector<cards::Chip> chips;
    for (const auto &p : lobby.players) {
        cards::Chip c;
        c.text = p.count > 1 ? p.name + " \xC3\x97" + std::to_string(p.count) : p.name;
        c.fill = Mix(pal.surface, pal.text, 0.07f);
        c.fg = pal.text;
        c.face = Face(p.name, p.avatar);
        c.mark = LookOf(p.on).icon;
        chips.push_back(std::move(c));
    }
    if (lobby.more_players > 0) {
        cards::Chip more;
        more.text = "+" + std::to_string(lobby.more_players);
        more.fill = Mix(pal.surface, pal.text, 0.07f);
        more.fg = pal.text_muted;
        chips.push_back(std::move(more));
    }
    // a room says what it does by its state alone, in the player's words
    const std::string state_name = lobby.code.empty() ? lobby.state_name : lobby.state.empty() ? "" : Fill(text_, lobby.state == "racing" ? "game.room.racing" : "game.room.waiting");
    float cy = y + pad + 40 + 26 + 8 + 22 + (state_name.empty() && lobby.course.empty() ? 0 : 44);
    float cx = x0 + pad;
    std::vector<std::pair<float, float>> at;
    for (const auto &c : chips) {
        const float w = std::min(cards::ChipWidth(ui, c), x1 - x0 - 2 * pad);
        if (cx + w > x1 - pad && cx > x0 + pad) cx = x0 + pad, cy += c.height + 10;
        at.emplace_back(cx, cy);
        cx += w + 10;
    }
    const bool room = !lobby.code.empty() && on_join && room_problem;
    const float join_y = (chips.empty() ? cy - 10 : cy + 44) + 18, join_h = 60;
    const float bottom = (room ? join_y + join_h : chips.empty() ? cy - 10 : cy + 44) + pad;
    if (!draw) return bottom - top;

    const kit::Rect r{x0, y, x1, bottom};
    const uint32_t fill = live ? Mix(pal.surface, accent, 0.10f) : pal.surface;
    const bool pick = on_player && !lobby.players.empty();
    const std::string problem = room ? room_problem(lobby) : "";
    const bool join = room && problem.empty();
    const std::string id = "game.lobby." + (room ? lobby.code : std::to_string(n));
    const kit::Reply reply = cards::Card(ui, id, r, fill, live ? WithAlpha(accent, 0.55f) : WithAlpha(pal.rule, 1), 22, pick || join ? 0u : kit::kStopInert);
    if (reply.activated && join) {
        on_join(lobby);
    } else if (reply.activated && pick) { // its players, one to open
        lobby_players_.clear();
        kit::ModalSpec modal;
        modal.id = "game.lobby.players";
        modal.title = Fill(text_, "profile.lobby.title");
        modal.body = Fill(text_, "profile.lobby.body");
        for (const auto &p : lobby.players) {
            lobby_players_.push_back(p.name);
            kit::ModalChoice choice;
            choice.label = p.name;
            choice.art = Face(p.name, p.avatar);
            choice.mark = LookOf(p.on).icon;
            if (p.count > 1) choice.caption = "\xC3\x97" + std::to_string(p.count);
            modal.choices.push_back(std::move(choice));
        }
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
    }
    y += pad;
    ui.TextFit(kit::Weight::ExtraBold, 32, x0 + pad, y, pal.text, lobby.kind_name.empty() ? Fill(text_, "game.room.unnamed") : lobby.kind_name, x1 - x0 - 2 * pad - 120);
    const std::string seats = std::to_string(lobby.taken) + "/" + std::to_string(lobby.capacity);
    const float sw = ui.TextWidth(kit::Weight::Bold, 26, seats);
    ui.Text(kit::Weight::Bold, 26, x1 - pad - sw, y + 4, live ? cards::Mix(accent, pal.text, 0.25f) : pal.text_muted, seats);
    y += 40 + 26;
    // the seats taken
    const float mx0 = x0 + pad, mx1 = x1 - pad;
    ui.RectFill(mx0, y, mx1, y + 8, Mix(pal.surface, pal.text, 0.10f), 4);
    const float share = lobby.capacity > 0 ? std::clamp(static_cast<float>(lobby.taken) / static_cast<float>(lobby.capacity), 0.0f, 1.0f) : 0;
    if (share > 0) ui.RectFill(mx0, y, std::max(mx0 + 8, mx0 + (mx1 - mx0) * share), y + 8, accent, 4);
    y += 8 + 22;
    if (!state_name.empty() || !lobby.course.empty()) {
        float tx = x0 + pad;
        ui.Disc(tx + 6, y + 16, 6, live ? pal.good : pal.warn);
        tx += 22;
        if (!state_name.empty()) {
            const std::string state = state_name + (lobby.course.empty() ? "" : " \xC2\xB7");
            ui.Text(kit::Weight::Regular, 24, tx, y, pal.text_muted, state);
            tx += ui.TextWidth(kit::Weight::Regular, 24, state) + 8;
        }
        if (!lobby.course.empty()) ui.TextFit(kit::Weight::Bold, 24, tx, y, pal.text, lobby.course, x1 - pad - tx);
    }
    for (size_t i = 0; i < chips.size(); ++i) {
        cards::Chip c = chips[i];
        if (cards::ChipWidth(ui, c) > x1 - x0 - 2 * pad) c.text = c.text.substr(0, 16) + "\xE2\x80\xA6";
        cards::DrawChip(ui, c, at[i].first, at[i].second);
        if (!*c.mark) continue; // only a player's chip has one, and theirs come first
        const kit::Rect mark = cards::ChipMark(ui, c, at[i].first, at[i].second);
        if (ui.HoveredAt(id, mark)) ui.ShowMarkTip(LookOf(lobby.players[i].on).name, mark, false);
    }
    if (room) { // what the card does, or why it does nothing
        const std::string words = join ? Fill(text_, "game.room.join") : Fill(text_, "game.room." + problem, {{"version", lobby.version}});
        const float mid = join_y + join_h / 2, left = x0 + pad, right = x1 - pad;
        if (join) {
            const uint32_t fg = cards::OnColour(accent);
            const float tw = ui.TextWidth(kit::Weight::ExtraBold, 26, words), tx = (left + right - tw - 40) / 2;
            ui.RectFill(left, join_y, right, join_y + join_h, accent, 14);
            ui.IconFill("fill.play", tx, mid - 14, 28, fg, accent);
            ui.Text(kit::Weight::ExtraBold, 26, tx + 40, mid - 26 * kit::kLine / 2, fg, words);
        } else {
            ui.RectFill(left, join_y, right, join_y + join_h, Mix(pal.surface, pal.text, 0.05f), 14);
            const float tw = std::min(ui.TextWidth(kit::Weight::SemiBold, 22, words), right - left - 32);
            ui.TextFit(kit::Weight::SemiBold, 22, (left + right - tw) / 2, mid - 22 * kit::kLine / 2, pal.text_muted, words, right - left - 32);
        }
    }
    return bottom - top;
}

float GameCommunityView::Lobbies(kit::Ui &ui, const core::online::CommunitySnapshot &c, bool infinitys, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    if (const auto picked = ui.PollModal("game.lobby.players");
        picked.state == kit::ModalResult::Choice && on_player && picked.index >= 0 && static_cast<size_t>(picked.index) < lobby_players_.size())
        on_player(lobby_players_[static_cast<size_t>(picked.index)]);
    if (!infinitys) return Empty(ui, Fill(text_, "game.lobbies.elsewhere"), x0, y, x1);
    if (!c.lobbies)
        return Empty(ui, Fill(text_, c.loading ? "game.community.loading" : c.no_lobbies ? "game.lobbies.unsupported" : "game.community.offline"), x0, y, x1);
    const core::online::Lobbies &l = *c.lobbies;
    // who is on: online, in lobbies, searching
    float cx = x0;
    auto stat = [&](const std::string &text, uint32_t dot) {
        cards::Chip chip;
        chip.text = text;
        chip.fill = pal.surface;
        chip.fg = pal.text;
        chip.dot = dot;
        chip.height = 52;
        chip.em = 24;
        cx += cards::DrawChip(ui, chip, cx, y) + 12;
    };
    if (!l.rooms) stat(Fill(text_, "game.lobbies.online", {{"count", std::to_string(l.online)}}), pal.good);
    stat(Fill(text_, "game.lobbies.in", {{"count", std::to_string(l.in_lobbies)}}), accent);
    if (!l.rooms) stat(Fill(text_, "game.lobbies.searching", {{"count", std::to_string(l.searching)}}), pal.warn);
    y += 52 + 30;
    if (l.lobbies.empty()) return y + Empty(ui, Fill(text_, l.supported ? "game.lobbies.none" : "game.lobbies.unsupported"), x0, y, x1) - top;
    // a grid of cards, a row as tall as its tallest
    const int cols = x1 - x0 >= 1500 ? 3 : 2;
    const float gap = 24, w = (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    for (size_t i = 0; i < l.lobbies.size() && i < 30; i += static_cast<size_t>(cols)) {
        float row_h = 0;
        for (size_t j = i; j < i + static_cast<size_t>(cols) && j < l.lobbies.size(); ++j) {
            const float lx = x0 + static_cast<float>(j - i) * (w + gap);
            row_h = std::max(row_h, LobbyCard(ui, l.lobbies[j], static_cast<int>(j), accent, lx, y, lx + w, false));
        }
        for (size_t j = i; j < i + static_cast<size_t>(cols) && j < l.lobbies.size(); ++j) {
            const float lx = x0 + static_cast<float>(j - i) * (w + gap);
            LobbyCard(ui, l.lobbies[j], static_cast<int>(j), accent, lx, y, lx + w, true);
        }
        y += row_h + gap;
    }
    return y - top;
}

// ---- the leaderboard

std::string GameCommunityView::Score(const Leaderboard &b, const BoardRow &r) const {
    if (const OwnBoard *own = b.Own()) return cards::Amount(r.value, own->columns.front().time);
    if (b.kind != "vr") return cards::Thousands(r.points);
    return cards::Thousands(r.vr);
}

std::string GameCommunityView::Name(const BoardRow &r) const { return r.name.empty() ? Fill(text_, "game.board.unnamed") : r.name; }

std::string GameCommunityView::Unit(const Leaderboard &b) const {
    if (const OwnBoard *own = b.Own()) {
        const core::online::BoardColumn &score = own->columns.front();
        return score.time || score.title.empty() ? "" : " " + score.title; // a time says what it is
    }
    return b.kind == "vr" ? " VR" : "";
}

std::string GameCommunityView::Under(const Leaderboard &b, const BoardRow &r) const {
    if (const OwnBoard *own = b.Own()) { // "Deaths 34 · Best lap 1:23.456 · B+"
        std::string out;
        auto add = [&](const std::string &part) { out += (out.empty() ? "" : " \xC2\xB7 ") + part; };
        for (size_t i = 0; i < r.also.size() && i + 1 < own->columns.size(); ++i) {
            const core::online::BoardColumn &column = own->columns[i + 1];
            add((column.title.empty() ? "" : column.title + " ") + cards::Amount(r.also[i], column.time));
        }
        if (!r.note.empty()) add(r.note);
        return out;
    }
    if (b.kind == "ranked") return Fill(text_, "game.board.record", {{"wins", std::to_string(r.wins)}, {"losses", std::to_string(r.losses)}});
    return r.races >= 0 ? Fill(text_, "game.board.races", {{"races", std::to_string(r.races)}}) : "";
}

// The head of a game's own leaderboards: the one shown, whose card opens the others, its periods beside it (under it on a
// narrow page), and that nobody checks its results where that is so.
float GameCommunityView::OwnHead(kit::Ui &ui, const Leaderboard &b, uint32_t accent, std::string *scope, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const std::vector<OwnBoard> &boards = *b.boards;
    const OwnBoard &shown = *b.Own();
    const float top = y, h = 96, gap = 16;
    std::vector<std::string> periods;
    float pw = 150;
    if (shown.periods.size() > 1)
        for (const std::string &p : shown.periods) {
            periods.push_back(Fill(text_, "game.board.period." + p));
            pw = std::max(pw, ui.TextWidth(kit::Weight::Bold, 26, periods.back()) + 48);
        }
    const float n = static_cast<float>(periods.size());
    const bool beside = x1 - x0 - n * (pw + gap) >= 460;
    const float bx1 = beside ? x1 - n * (pw + gap) : x1;

    const bool pick = boards.size() > 1 && scope;
    float tx0 = x0, tx1 = bx1;
    if (pick) {
        if (cards::Card(ui, "game.board.pick", {x0, y, bx1, y + h}, pal.surface, WithAlpha(pal.rule, 1), 18).activated) {
            boards_.clear();
            kit::ModalSpec modal;
            modal.id = "game.board.choose";
            modal.title = Fill(text_, "game.board.choose");
            for (const OwnBoard &o : boards) {
                boards_.push_back(o.id);
                modal.choices.push_back({o.title, o.group, o.id == shown.id});
            }
            modal.bottom = Fill(text_, "common.cancel");
            ui.OpenModal(modal);
        }
        ui.Icon("chevronDown", bx1 - 24 - 32, y + (h - 32) / 2, 32, pal.text_muted, 2.4f);
        tx0 += 26, tx1 -= 24 + 32 + 20;
    }
    if (shown.group.empty()) {
        ui.TextFit(kit::Weight::ExtraBold, 38, tx0, y + (h - 38 * kit::kLine) / 2, pal.text, shown.title, tx1 - tx0);
    } else {
        ui.TextFit(kit::Weight::Bold, 21, tx0, y + 13, Mix(accent, pal.text, 0.2f), shown.group, tx1 - tx0);
        ui.TextFit(kit::Weight::ExtraBold, 36, tx0, y + 38, pal.text, shown.title, tx1 - tx0);
    }
    if (!periods.empty()) {
        float px = bx1 + gap;
        if (!beside) y += h + 12, px = x0, pw = (x1 - x0 - gap * (n - 1)) / n;
        const float ph = beside ? h : 72;
        ui.BeginGroup("game.board.periods");
        for (size_t i = 0; i < periods.size(); ++i) {
            const bool on = shown.periods[i] == b.period;
            if (cards::Card(ui, "game.board.period." + shown.periods[i], {px, y, px + pw, y + ph}, on ? Mix(pal.surface, accent, 0.14f) : pal.surface_alt,
                            on ? WithAlpha(accent, 0.8f) : WithAlpha(pal.rule, 1), 18)
                    .activated &&
                scope)
                *scope = shown.id + "/" + shown.periods[i];
            const float w = std::min(ui.TextWidth(kit::Weight::Bold, 26, periods[i]), pw - 24);
            ui.TextFit(kit::Weight::Bold, 26, px + (pw - w) / 2, y + (ph - 26 * kit::kLine) / 2, on ? pal.text : pal.text_muted, periods[i], pw - 24);
            px += pw + gap;
        }
        ui.EndGroup();
        y += ph;
    } else {
        y += h;
    }
    const auto note = [&](const char *key) {
        ui.TextFit(kit::Weight::Regular, 22, x0 + 4, y + 14, pal.text_faint, Fill(text_, key), x1 - x0 - 8);
        y += 14 + 22 * kit::kLine;
    };
    if (b.old) note("game.board.offline");
    if (!shown.checked) note("game.board.unchecked");
    const kit::ModalResult picked = ui.PollModal("game.board.choose");
    if (picked.state == kit::ModalResult::Choice && scope && picked.index >= 0 && static_cast<size_t>(picked.index) < boards_.size())
        *scope = boards_[static_cast<size_t>(picked.index)] + "/" + b.period; // the same period, where it has it
    return y + 30 - top;
}

float GameCommunityView::Modes(kit::Ui &ui, const Leaderboard &b, uint32_t accent, std::string *scope, float x0, float y, float x1) {
    if (b.modes.size() < 2) return 0;
    const auto &pal = ui.theme.pal;
    const float gap = 16, h = 104, n = static_cast<float>(b.modes.size());
    const float w = (x1 - x0 - gap * (n - 1)) / n;
    ui.BeginGroup("game.board.modes");
    for (size_t i = 0; i < b.modes.size(); ++i) {
        const auto &m = b.modes[i];
        const float mx = x0 + static_cast<float>(i) * (w + gap);
        const bool on = m.scope == b.scope;
        const kit::Rect r{mx, y, mx + w, y + h};
        const kit::Reply reply = cards::Card(ui, "game.board.mode." + m.scope, r, on ? Mix(pal.surface, accent, 0.14f) : pal.surface_alt,
                                             on ? WithAlpha(accent, 0.8f) : WithAlpha(pal.rule, 1), 18);
        if (reply.activated && scope) *scope = m.scope;
        ui.TextFit(kit::Weight::ExtraBold, 28, mx + 22, y + 16, on ? pal.text : pal.text_muted, m.name, w - 110);
        ui.TextFit(kit::Weight::Regular, 22, mx + 22, y + 58, pal.text_faint, m.rackets, w - 44);
        const std::string count = std::to_string(m.players);
        const float cw = std::max(44.0f, ui.TextWidth(kit::Weight::Bold, 22, count) + 26);
        ui.RectFill(mx + w - 18 - cw, y + 18, mx + w - 18, y + 54, on ? accent : Mix(pal.surface_alt, pal.text, 0.1f), 18);
        ui.Text(kit::Weight::Bold, 22, mx + w - 18 - cw + (cw - ui.TextWidth(kit::Weight::Bold, 22, count)) / 2, y + 36 - 22 * kit::kLine / 2,
                on ? cards::OnColour(accent) : pal.text_muted, count);
    }
    ui.EndGroup();
    return h + 30;
}

float GameCommunityView::Podium(kit::Ui &ui, const Leaderboard &b, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float gap = 20, total = x1 - x0 - 2 * gap;
    const float side = total / 3.18f, mid = total - 2 * side;
    const float tall = 320, short_ = 280;
    // second, first, third
    const int order[] = {1, 0, 2};
    const uint32_t medal[] = {kGold, kSilver, kBronze};
    float x = x0;
    for (int k = 0; k < 3; ++k) {
        const int place = order[k];
        const float w = place == 0 ? mid : side;
        if (static_cast<size_t>(place) >= b.rows.size()) {
            x += w + gap;
            continue;
        }
        const BoardRow &r = b.rows[static_cast<size_t>(place)];
        const int shown = b.Own() ? std::clamp(r.rank, 1, 3) : place + 1; // two may share a place on a game's own board
        const uint32_t colour = medal[shown - 1];
        const bool open = on_player && !r.name.empty();
        const std::string name = Name(r);
        const float h = place == 0 ? tall : short_, top = y + 26 + (tall - h);
        const kit::Rect rect{x, top, x + w, top + h};
        const uint32_t tint = Mix(pal.surface, colour, place == 0 ? 0.22f : 0.13f);
        const kit::Reply reply = ui.Stop("game.board.podium." + std::to_string(place), rect, open ? 0u : kit::kStopInert);
        if (reply.activated && open) on_player(r.name);
        if (reply.focused) ui.FocusRing(rect.x0 - 8, rect.y0 - 8, rect.x1 + 8, rect.y1 + 8, 32, 0, ui.theme.m.ring);
        ui.RectGradient(rect.x0, rect.y0, rect.x1, rect.y1, tint, pal.surface, 24);
        ui.RectLine(rect.x0, rect.y0, rect.x1, rect.y1, WithAlpha(colour, place == 0 ? 0.55f : 0.25f), 24, 2);
        // the place, on the card's top edge
        const float cx = (rect.x0 + rect.x1) / 2;
        ui.Disc(cx, rect.y0, 24, colour);
        const std::string n = std::to_string(shown);
        ui.Text(kit::Weight::ExtraBold, 26, cx - ui.TextWidth(kit::Weight::ExtraBold, 26, n) / 2, rect.y0 - 26 * kit::kLine / 2, 0xFF2A1D00, n);
        const float face = place == 0 ? 112 : 88, fy = rect.y0 + 40;
        ui.Disc(cx, fy + face / 2, face / 2 + 5, colour);
        ui.DrawArt(Face(name, r.avatar), cx - face / 2, fy, face);
        const float ny = fy + face + 20;
        const float nw = std::min(ui.TextWidth(kit::Weight::ExtraBold, 32, name), w - 40);
        ui.TextFit(kit::Weight::ExtraBold, 32, cx - nw / 2, ny, pal.text, name, w - 40);
        // the score: VR, or the grade and the points
        const std::string score = Score(b, r);
        std::string unit = Unit(b);
        const float sw = ui.TextWidth(kit::Weight::Bold, 28, score);
        if (sw + ui.TextWidth(kit::Weight::SemiBold, 22, unit) > w - 40) unit.clear();
        const float uw = ui.TextWidth(kit::Weight::SemiBold, 22, unit);
        const float gw = b.kind == "ranked" && !r.grade.empty() ? std::max(36.0f, ui.TextWidth(kit::Weight::ExtraBold, 22, r.grade) + 22) + 12 : 0;
        float sx = cx - (gw + sw + uw) / 2;
        const float sy = ny + 54;
        if (gw > 0) sx += cards::DrawGrade(ui, r.grade, sx, sy + 19, 22) + 12;
        ui.Text(kit::Weight::Bold, 28, sx, sy, pal.text_muted, score);
        if (!unit.empty()) ui.Text(kit::Weight::SemiBold, 22, sx + sw, sy + 6, pal.text_faint, unit);
        if (const std::string under = b.Own() ? Under(b, r) : ""; !under.empty()) {
            const float aw = std::min(ui.TextWidth(kit::Weight::Regular, 19, under), w - 32);
            ui.TextFit(kit::Weight::Regular, 19, cx - aw / 2, sy + 38, pal.text_faint, under, w - 32);
        }
        x += w + gap;
    }
    return tall + 26 + 30;
}

float GameCommunityView::Place(kit::Ui &ui, const Leaderboard &b, const BoardRow &r, size_t n, bool mine, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const bool open = on_player && !r.name.empty();
    const std::string name = Name(r);
    const float h = 88;
    const kit::Rect rect{x0, y, x1, y + h};
    if (cards::Card(ui, "game.board." + std::to_string(r.rank) + "." + (r.name.empty() ? "#" + std::to_string(n) : r.name), rect,
                    mine ? Mix(pal.surface, accent, 0.12f) : pal.surface_alt, mine ? WithAlpha(accent, 0.8f) : 0, 18, open ? 0u : kit::kStopInert)
            .activated &&
        open)
        on_player(r.name);
    const std::string rank = std::to_string(r.rank);
    ui.Text(kit::Weight::ExtraBold, 28, x0 + 64 - ui.TextWidth(kit::Weight::ExtraBold, 28, rank) / 2, y + (h - 28 * kit::kLine) / 2, pal.text_muted, rank);
    ui.DrawArt(Face(name, r.avatar), x0 + 116, y + (h - 56) / 2, 56);
    float nx = x0 + 116 + 56 + 22;
    const std::string sub = Under(b, r);
    const float name_y = sub.empty() ? y + (h - 30 * kit::kLine) / 2 : y + 10;
    ui.TextFit(kit::Weight::ExtraBold, 30, nx, name_y, r.name.empty() ? pal.text_muted : pal.text, name, (x1 - x0) * 0.5f);
    if (mine) {
        cards::Chip you;
        you.text = Fill(text_, "game.board.me");
        you.fill = accent;
        you.fg = cards::OnColour(accent);
        you.height = 34;
        you.em = 19;
        you.weight = kit::Weight::Bold;
        cards::DrawChip(ui, you, nx + std::min(ui.TextWidth(kit::Weight::ExtraBold, 30, name), (x1 - x0) * 0.5f) + 16, name_y + 4);
    }
    if (!sub.empty()) ui.TextFit(kit::Weight::Regular, 22, nx, y + 50, pal.text_faint, sub, (x1 - x0) * 0.6f);
    // the score at the right: VR in a quieter unit, or the grade beside the points
    const std::string score = Score(b, r);
    float rx = x1 - 36;
    if (const std::string unit = Unit(b); !unit.empty() && ui.TextWidth(kit::Weight::SemiBold, 22, unit) < (x1 - x0) * 0.2f) {
        const float uw = ui.TextWidth(kit::Weight::SemiBold, 22, unit);
        ui.Text(kit::Weight::SemiBold, 22, rx - uw, y + (h - 22 * kit::kLine) / 2 + 3, pal.text_faint, unit);
        rx -= uw;
    }
    const float sw = ui.TextWidth(kit::Weight::ExtraBold, 30, score);
    ui.Text(kit::Weight::ExtraBold, 30, rx - sw, y + (h - 30 * kit::kLine) / 2, pal.text, score);
    if (b.kind == "ranked" && !r.grade.empty()) {
        const float gw = std::max(36.0f, ui.TextWidth(kit::Weight::ExtraBold, 22, r.grade) + 22);
        cards::DrawGrade(ui, r.grade, rx - sw - 20 - gw, y + h / 2, 22);
    }
    return h + 12;
}

float GameCommunityView::Board(kit::Ui &ui, const core::online::CommunitySnapshot &c, uint32_t accent, std::string *scope, float x0, float y,
                               float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    if (!c.board) {
        using NoBoard = core::online::CommunitySnapshot::NoBoard;
        const char *why = c.loading || c.no_board == NoBoard::Coming ? "game.community.loading"
                          : c.no_board == NoBoard::Away              ? "game.board.offline"
                          : c.error.empty()                          ? "game.board.none"
                                                                     : "game.community.offline";
        return Empty(ui, Fill(text_, why), x0, y, x1);
    }
    const Leaderboard &b = *c.board;
    y += Modes(ui, b, accent, scope, x0, y, x1);
    if (b.Own()) {
        y += OwnHead(ui, b, accent, scope, x0, y, x1);
        if (b.rows.empty()) {
            using Lines = Leaderboard::Lines;
            const char *why = b.lines == Lines::Coming ? "game.community.loading" : b.lines == Lines::Away ? "game.board.offline" : "game.board.empty";
            return y + Empty(ui, Fill(text_, why), x0, y, x1) - top;
        }
    }
    if (b.kind != "vr" && !b.month.empty()) {
        ui.Text(kit::Weight::Bold, 22, x0, y, accent == 0 ? pal.accent : Mix(accent, pal.text, 0.2f), Fill(text_, b.kind == "points" ? "game.board.points" : "game.board.ranked"));
        std::string month = b.month; // "2026-12": "December 2026", in the player's words
        if (month.size() == 7 && month[4] == '-')
            if (const int n = std::atoi(month.c_str() + 5); n >= 1 && n <= 12)
                month = Fill(text_, "game.board.month", {{"month", Fill(text_, "month." + std::to_string(n))}, {"year", month.substr(0, 4)}});
        ui.Text(kit::Weight::ExtraBold, 52, x0, y + 30, pal.text, month);
        y += 30 + 52 * kit::kLine + 20;
    }
    if (b.rows.empty()) return y + Empty(ui, Fill(text_, b.kind == "points" ? "game.board.points.none" : "game.board.none"), x0, y, x1) - top;
    // the podium in a narrower column, the places under it
    const float inset = std::max(0.0f, (x1 - x0 - 1400) / 2), px0 = x0 + inset, px1 = x1 - inset;
    y += Podium(ui, b, px0, y, px1);
    for (size_t i = 3; i < b.rows.size() && i < 50; ++i) y += Place(ui, b, b.rows[i], i, b.me && b.rows[i].name == b.me->name, accent, px0, y, px1);
    const bool me_listed = b.me && std::any_of(b.rows.begin(), b.rows.end(), [&](const BoardRow &r) { return r.name == b.me->name; });
    if (b.me && !me_listed) {
        y += 14;
        ui.Text(kit::Weight::Bold, 24, px0 + 8, y, pal.text_muted, Fill(text_, "game.board.you"));
        y += 44;
        y += Place(ui, b, *b.me, b.rows.size(), true, accent, px0, y, px1);
    }
    y += 10;
    const std::string total = Fill(text_, "game.board.total", {{"count", cards::Thousands(b.total)}});
    ui.Text(kit::Weight::Regular, 24, (px0 + px1 - ui.TextWidth(kit::Weight::Regular, 24, total)) / 2, y, pal.text_faint, total);
    y += 38;
    if (b.Own()) return y + 12 - top; // from the server itself, no hourly copy; its head says when it is away
    const std::string updated = UpdatedHourly(text_, b.at, static_cast<int64_t>(std::time(nullptr)));
    ui.Text(kit::Weight::Regular, 22, (px0 + px1 - ui.TextWidth(kit::Weight::Regular, 22, updated)) / 2, y, pal.text_faint, updated);
    return y + 50 - top;
}

// ---- servers

bool GameCommunityView::OnInfinitys(const core::games::InfinityProfile &game, const std::vector<core::games::PlayPlace> &places) const {
    if (std::any_of(places.begin(), places.end(), [](const auto &p) { return p.on; })) return false;
    if (game.rooms) return true; // its rooms are the players' own, on any server
    const std::string chosen = choice_.Chosen(game.id);
    const auto servers = chosen.empty() ? std::vector<core::online::ServerListing>{} : servers_.Servers(game.server_game);
    return std::none_of(servers.begin(), servers.end(), [&](const auto &s) { return s.address == chosen && !s.official; });
}

std::string GameCommunityView::ServerInUse(const core::games::InfinityProfile &game, const std::vector<core::games::PlayPlace> &places) const {
    for (const auto &p : places)
        if (p.on) return p.server.name;
    if (game.server_game.empty()) return "";
    const auto servers = servers_.Servers(game.server_game);
    const std::string chosen = choice_.Chosen(game.id);
    if (chosen.empty()) {
        const auto *automatic = core::online::AutomaticServer(servers);
        return automatic ? automatic->name : "";
    }
    for (const auto &s : servers)
        if (s.address == chosen) return s.name.empty() ? Host(s.address) : s.name;
    return Host(chosen);
}

float GameCommunityView::Servers(kit::Ui &ui, const core::games::InfinityProfile &game, const std::vector<core::games::PlayPlace> &places,
                                 const std::function<void(const std::string &)> &on_place, bool enabled, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    const std::vector<core::online::ServerListing> servers = servers_.Servers(game.server_game);
    const std::string chosen = choice_.Chosen(game.id);
    const core::online::ServerListing *automatic = core::online::AutomaticServer(servers);
    const bool listed = std::none_of(places.begin(), places.end(), [](const auto &p) { return p.on; }); // on one of these servers
    const auto pick = [&](const std::string &address) {
        choice_.Choose(game.id, address);
        if (!listed) on_place("");
    };
    const float inset = std::max(0.0f, (x1 - x0 - 1400) / 2);
    x0 += inset, x1 -= inset;
    auto card = [&](const std::string &id, bool on, bool official, bool community, const std::string &title, const std::string &line,
                    const core::online::ServerListing *s, const char *icon = "refresh") {
        const float h = 132;
        const kit::Rect r{x0, y, x1, y + h};
        const kit::Reply reply = cards::Card(ui, id, r, on ? Mix(pal.surface, accent, 0.10f) : pal.surface, on ? WithAlpha(accent, 0.85f) : WithAlpha(pal.rule, 1),
                                             22, enabled ? 0u : kit::kStopInert);
        const float keep = ui.SetAlpha(ui.Alpha() * (enabled ? 1.0f : 0.55f));
        ui.Icon(s ? "server" : icon, x0 + 32, y + (h - 48) / 2, 48, on ? Mix(accent, pal.text, 0.2f) : pal.text_muted, 2.2f);
        float tx = x0 + 32 + 48 + 28;
        ui.TextFit(kit::Weight::ExtraBold, 32, tx, y + 24, pal.text, title, (x1 - x0) * 0.45f);
        float bx = tx + std::min(ui.TextWidth(kit::Weight::ExtraBold, 32, title), (x1 - x0) * 0.45f) + 16;
        auto badge = [&](const std::string &text, uint32_t hue) {
            cards::Chip chip;
            chip.text = text;
            chip.fill = Mix(pal.surface, hue, 0.2f);
            chip.fg = Mix(hue, pal.text, 0.3f);
            chip.height = 34;
            chip.em = 19;
            chip.weight = kit::Weight::Bold;
            bx += cards::DrawChip(ui, chip, bx, y + 28) + 10;
        };
        if (official) badge(Fill(text_, "game.server.official"), pal.good);
        if (community) badge(Fill(text_, "game.server.community.badge"), pal.warn);
        if (s && !s->up) badge(Fill(text_, "game.server.offline"), pal.bad);
        ui.TextFit(kit::Weight::Regular, 23, tx, y + 76, pal.text_muted, line, (x1 - x0) * 0.55f);
        // its players, at the right
        if (s) {
            const std::string players = std::to_string(s->players) + " / " + std::to_string(s->capacity);
            const float pw = ui.TextWidth(kit::Weight::ExtraBold, 28, players), mx1 = x1 - 32, mx0 = mx1 - 240;
            ui.Text(kit::Weight::ExtraBold, 28, mx1 - pw, y + 26, pal.text, players);
            ui.RectFill(mx0, y + 78, mx1, y + 86, Mix(pal.surface, pal.text, 0.1f), 4);
            const float share = s->capacity > 0 ? std::clamp(static_cast<float>(s->players) / static_cast<float>(s->capacity), 0.0f, 1.0f) : 0;
            if (share > 0) ui.RectFill(mx0, y + 78, std::max(mx0 + 8, mx0 + 240 * share), y + 86, accent, 4);
            if (s->queued > 0) {
                const std::string q = Fill(text_, "game.server.queued", {{"count", std::to_string(s->queued)}});
                ui.Text(kit::Weight::Regular, 20, mx1 - ui.TextWidth(kit::Weight::Regular, 20, q), y + 96, pal.warn, q);
            }
        } else if (on) {
            ui.Icon("check", x1 - 32 - 40, y + (h - 40) / 2, 40, Mix(accent, pal.text, 0.2f), 3);
        }
        ui.SetAlpha(keep);
        y += h + 16;
        return reply.activated && enabled;
    };
    const std::string auto_line = automatic ? Fill(text_, "game.server.auto.caption", {{"server", automatic->name}}) : Fill(text_, "game.server.auto.none");
    if (card("game.server.auto", listed && chosen.empty(), false, false, Fill(text_, "game.server.auto.title"), auto_line, nullptr)) pick("");
    for (const auto &s : servers) {
        std::string line = Host(s.address);
        if (!s.region.empty()) line += " \xC2\xB7 " + s.region;
        if (!s.version.empty()) line += " \xC2\xB7 v" + s.version;
        if (card("game.server." + s.address, listed && s.address == chosen, s.official, !s.official, s.name.empty() ? Host(s.address) : s.name, line, &s))
            pick(s.address);
    }
    if (!chosen.empty() && std::none_of(servers.begin(), servers.end(), [&](const auto &s) { return s.address == chosen; }))
        if (card("game.server.kept", listed, false, true, Host(chosen), Fill(text_, "game.server.unlisted"), nullptr)) pick(chosen);
    for (const auto &p : places) {
        const core::games::OtherServers::Server &s = p.server;
        const std::string title = s.offline ? Fill(text_, "game.server.none") : s.name;
        const std::string line = s.offline ? Fill(text_, "game.server.none.caption") : Fill(text_, !s.sign_in ? "game.server.other.caption" : "game.server.other.account", {{"service", s.name}});
        if (card("game.place." + s.value, p.on, false, false, title, line, nullptr, s.offline ? "monitor" : "server") && !p.on) on_place(s.value);
    }
    y += ui.Note(Fill(text_, "game.server.caption"), x0, y + 4, x1) + 10;
    return y - top;
}

} // namespace infinity::ui
