#include "ui/pages/ProfilePage.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <vector>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using cards::Mix;
using cards::Thousands;
using cards::WithAlpha;
using core::online::GameNumbers;
using core::online::Profile;
using core::online::ProfileFriend;
using core::online::ProfileSnapshot;
using core::online::RankedMode;

namespace {

constexpr uint64_t kRefreshMs = 60000;      // what they play changes: asked again every minute while open
constexpr float kPad = 28, kArt = 156;       // a game card's padding and picture
constexpr float kModeRow = 84, kModeGap = 10; // a ranked mode's row

// A game without a picture: the first letters of its words ("GoldenEye 007": "G0").
std::string Initials(const std::string &title) {
    std::string out;
    bool word = true;
    for (const char ch : title) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isspace(c)) {
            word = true;
            continue;
        }
        if (word && std::isalnum(c) && out.size() < 3) out += static_cast<char>(std::toupper(c));
        word = false;
    }
    return out;
}

} // namespace

ProfilePage::ProfilePage(INavigator &navigator, core::online::IPlayerProfiles &profiles, core::games::IGameService &games, IGameArt &art,
                         IRemotePictures &pictures, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), profiles_(profiles), games_(games), art_(art), pictures_(pictures), selection_(selection), text_(text),
      name_(selection.player) {
    selection_.player.clear();
}

const core::games::GameDescriptor *ProfilePage::GameOf(const std::string &portal_game) const {
    if (portal_game.empty()) return nullptr;
    for (const core::games::GameDescriptor &g : games_.Catalog().All())
        if (g.infinity.server_game == portal_game) return &g;
    return nullptr;
}

std::string ProfilePage::MonthName(const std::string &month) const {
    if (month.size() != 7 || month[4] != '-') return month;
    const int n = std::atoi(month.c_str() + 5);
    if (n < 1 || n > 12) return month;
    return Fill(text_, "game.board.month", {{"month", Fill(text_, "month." + std::to_string(n))}, {"year", month.substr(0, 4)}});
}

void ProfilePage::Open(const std::string &player) {
    selection_.player = player;
    navigator_.Push(kId);
}

void ProfilePage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    if (refreshed_at_ == 0) refreshed_at_ = ui.Now();
    if (ui.Pressed(kit::Pad::Y) || ui.Now() - refreshed_at_ > kRefreshMs) {
        profiles_.Refresh(name_);
        refreshed_at_ = ui.Now();
    }
    const ProfileSnapshot s = profiles_.Snapshot(name_);
    if (!s.profile) {
        Problem(ui, s);
        ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Y, Fill(text_, "profile.refresh")}});
        return;
    }
    const Profile &p = *s.profile;

    // one page that scrolls: the band, the games, the friends
    const float bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("profile.page", kit::Rect{0, 0, ui.W(), bottom});
    const float inset = std::max(m.margin + 8, (ui.W() - 2000) / 2), x0 = inset, x1 = ui.W() - inset;
    float y = -off;
    y += Header(ui, p, core::online::NumbersByGame(p).size(), y, x0, x1);
    y += Games(ui, p, x0, y, x1);
    y += Friends(ui, p, x0, y, x1);
    ui.EndScroll(y + off + 40);

    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}, {kit::Pad::Y, Fill(text_, "profile.refresh")}});
}

// No profile to show: loading, or why not, in the middle of the page.
void ProfilePage::Problem(kit::Ui &ui, const ProfileSnapshot &s) {
    using P = ProfileSnapshot::Problem;
    const auto &pal = ui.theme.pal;
    ui.PageHeader("user", name_.empty() ? Fill(text_, "profile.title") : name_);
    const float cx = ui.W() / 2, cy = (ui.theme.m.header + ui.H() - ui.theme.m.hint_bar) / 2, w = std::min(1000.0f, ui.W() - 2 * ui.theme.m.margin);
    if (s.loading || s.problem == P::None) {
        ui.Spinner(cx, cy - 40, 56);
        const std::string loading = Fill(text_, "profile.loading");
        ui.Text(kit::Weight::SemiBold, 28, cx - ui.TextWidth(kit::Weight::SemiBold, 28, loading) / 2, cy + 20, pal.text_muted, loading);
        return;
    }
    const char *icon = "warning", *key = "profile.error.unavailable";
    if (s.problem == P::Offline) icon = "signalOff", key = "profile.error.offline";
    if (s.problem == P::SignedOut) icon = "lock", key = "profile.error.signed_out";
    if (s.problem == P::NotFound) icon = "user", key = "profile.error.not_found";
    ui.Icon(icon, cx - 36, cy - 110, 72, pal.text_muted, 2.4f);
    const std::string why = Fill(text_, key, {{"name", name_}});
    const auto lines = ui.Lines(kit::Weight::SemiBold, 30, why, w);
    float y = cy - 10;
    for (const std::string &line : lines) {
        ui.Text(kit::Weight::SemiBold, 30, cx - ui.TextWidth(kit::Weight::SemiBold, 30, line) / 2, y, pal.text, line);
        y += 42;
    }
}

// The band at the top: the game they play now behind it (else the accent's glow), the big avatar ringed in their
// state's colour, the gamertag, how they relate to the player, what they do now, and their counts at the right.
float ProfilePage::Header(kit::Ui &ui, const Profile &p, size_t games, float top, float x0, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 400, bottom = top + h;
    const core::games::GameDescriptor *playing = GameOf(p.playing_game);
    const uint32_t accent = playing && playing->infinity.accent ? playing->infinity.accent : pal.accent;
    const uint32_t bg = pal.background & 0x00FFFFFFu;
    if (const Picture hero = playing ? art_.Get(playing->Id(), ArtKind::Hero) : Picture()) {
        ui.Image(hero.id, hero.w, hero.h, 0, top, ui.W(), bottom);
        ui.RectSweep(0, top, ui.W(), bottom, bg | 0xD8000000u, bg | 0x70000000u); // the name's side darker
        ui.RectFade(0, top + h * 0.45f, ui.W(), bottom + 1, bg, pal.background);
    } else {
        ui.RectGradient(0, top, ui.W(), bottom, Mix(pal.background, accent, 0.28f), pal.background, 0);
    }

    // the avatar, in a ring of their state's colour
    const bool busy = !p.playing_title.empty();
    const uint32_t state = busy ? pal.good : p.online ? pal.accent : pal.text_faint;
    const float size = 200, ax = x0 + 8, ay = top + (h - size) / 2 + 10, acx = ax + size / 2, acy = ay + size / 2;
    ui.Disc(acx, acy, size / 2 + 9, state);
    ui.Disc(acx, acy, size / 2 + 3, pal.background);
    kit::Art face;
    face.avatar = true;
    face.round = true;
    face.name = p.name;
    face.image = pictures_.Avatar(p.avatar).id;
    ui.DrawArt(face, ax, ay, size);

    // the counts at the right: games with numbers, friends (when the list can be seen)
    struct Count {
        std::string value, label;
    };
    std::vector<Count> counts = {{std::to_string(games), Fill(text_, "profile.games")}};
    if (p.friends_visible) counts.push_back({std::to_string(p.friends.size()), Fill(text_, "profile.friends")});
    float cx1 = x1;
    for (auto it = counts.rbegin(); it != counts.rend(); ++it) {
        const float cw = std::max({150.0f, ui.TextWidth(kit::Weight::ExtraBold, 52, it->value), ui.TextWidth(kit::Weight::Bold, 20, it->label)}) + 48;
        const float cy0 = acy - 66;
        ui.RectFill(cx1 - cw, cy0, cx1, cy0 + 132, WithAlpha(pal.surface, 0.72f), 22);
        ui.RectLine(cx1 - cw, cy0, cx1, cy0 + 132, WithAlpha(pal.rule, 1), 22, 1.5f);
        ui.Text(kit::Weight::ExtraBold, 52, cx1 - cw / 2 - ui.TextWidth(kit::Weight::ExtraBold, 52, it->value) / 2, cy0 + 14, pal.text, it->value);
        ui.Text(kit::Weight::Bold, 20, cx1 - cw / 2 - ui.TextWidth(kit::Weight::Bold, 20, it->label) / 2, cy0 + 88, pal.text_muted, it->label);
        cx1 -= cw + 20;
    }

    // the gamertag, and beside it the relation (the player's own, a friend)
    const float tx = ax + size + 56, tmax = std::max(200.0f, cx1 - 40 - tx);
    float ty = acy - 112;
    ui.TextFit(kit::Weight::ExtraBold, 72, tx, ty, pal.text, p.name, tmax - 160);
    const std::string relation = p.relation == "owner" ? Fill(text_, "game.board.me") : p.relation == "friend" ? Fill(text_, "profile.relation.friend") : "";
    if (!relation.empty()) {
        cards::Chip chip;
        chip.text = relation;
        chip.fill = WithAlpha(accent, 0.9f);
        chip.fg = cards::OnColour(accent);
        chip.height = 40;
        chip.em = 20;
        chip.weight = kit::Weight::Bold;
        cards::DrawChip(ui, chip, tx + std::min(ui.TextWidth(kit::Weight::ExtraBold, 72, p.name), tmax - 160) + 20, ty + 30);
    }
    ty += 72 * kit::kLine + 6;

    // what they do now: playing (what, and where in it), online, or offline
    const std::string now = busy ? Fill(text_, "friends.playing", {{"game", p.playing_title}})
                                 : Fill(text_, p.online ? "friends.state.online" : "friends.state.offline");
    ui.Disc(tx + 9, ty + 32 * kit::kLine / 2, 9, state);
    ui.TextFit(kit::Weight::Bold, 32, tx + 30, ty, busy ? Mix(pal.good, pal.text, 0.3f) : pal.text_muted, now, tmax - 30);
    if (busy) {
        std::string where = p.in_lobby ? p.playing_state : Fill(text_, "profile.in_menus");
        if (p.in_lobby && !p.playing_course.empty()) where += (where.empty() ? "" : " \xC2\xB7 ") + p.playing_course;
        if (!where.empty()) ui.TextFit(kit::Weight::Regular, 26, tx + 30, ty + 50, pal.text_muted, where, tmax - 30);
    }
    return h + 10;
}

// A card per game with numbers, two to a row on a wide page, each row as tall as its tallest.
float ProfilePage::Games(kit::Ui &ui, const Profile &p, float x0, float y, float x1) {
    const float top = y;
    y += ui.Section(Fill(text_, "profile.games"), x0, y, x1, 10);
    const std::vector<GameNumbers> games = core::online::NumbersByGame(p);
    if (games.empty()) return y + ui.Note(Fill(text_, "profile.games.none", {{"name", p.name}}), x0, y + 6, x1) + 30 - top;
    ui.BeginGroup("profile.games");
    const size_t cols = x1 - x0 >= 1300 ? 2 : 1;
    const float gap = 28, w = (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    for (size_t i = 0; i < games.size(); i += cols) {
        float row_h = 0;
        for (size_t j = i; j < i + cols && j < games.size(); ++j) row_h = std::max(row_h, CardHeight(games[j]));
        for (size_t j = i; j < i + cols && j < games.size(); ++j) {
            const float gx = x0 + static_cast<float>(j - i) * (w + gap);
            GameCard(ui, games[j], j == 0, gx, y, gx + w, row_h);
        }
        y += row_h + gap;
    }
    ui.EndGroup();
    return y - top + 10;
}

float ProfilePage::CardHeight(const GameNumbers &g) const {
    const size_t modes = g.ranked ? g.ranked->modes.size() : 0;
    return kPad + kArt + (modes ? 20 + static_cast<float>(modes) * (kModeRow + kModeGap) - kModeGap : 0) + kPad;
}

// A game's card: its picture, its name, its leaderboard place with VR and races, a ranked game's modes under them.
// A opens the game's leaderboard when the game is on Home.
void ProfilePage::GameCard(kit::Ui &ui, const GameNumbers &g, bool first, float x0, float y, float x1, float height) {
    const auto &pal = ui.theme.pal;
    const core::games::GameDescriptor *game = GameOf(g.game);
    const uint32_t accent = game && game->infinity.accent ? game->infinity.accent : pal.accent;
    const bool on_home = game && games_.Find(game->Id());
    const kit::Rect r{x0, y, x1, y + height};
    const unsigned flags = (on_home ? 0u : kit::kStopInert) | (first ? kit::kStopDefault : 0u);
    const kit::Reply reply = cards::Card(ui, "profile.game." + g.game, r, Mix(pal.surface, accent, 0.06f), WithAlpha(pal.rule, 1), 22, flags);
    if (reply.activated && on_home) {
        selection_.game_id = game->Id();
        selection_.tab = "board";
        navigator_.Push("game");
    }
    const std::string title = g.title.empty() && game ? game->Name() : g.title;

    // the picture, or the game's colour with its initials
    const float ax = x0 + kPad, ay = y + kPad;
    if (const Picture pic = game ? art_.Get(game->Id(), ArtKind::Square) : Picture()) {
        ui.Image(pic.id, pic.w, pic.h, ax, ay, ax + kArt, ay + kArt, 18);
    } else {
        ui.RectGradient(ax, ay, ax + kArt, ay + kArt, accent, Mix(accent, 0xFF000000u, 0.45f), 18);
        const std::string initials = game && !game->infinity.short_name.empty() ? game->infinity.short_name : Initials(title);
        const float em = initials.size() > 2 ? 40 : 52;
        const float iw = std::min(ui.TextWidth(kit::Weight::ExtraBold, em, initials), kArt - 20);
        ui.TextFit(kit::Weight::ExtraBold, em, ax + (kArt - iw) / 2, ay + (kArt - em * kit::kLine) / 2, cards::OnColour(accent), initials, kArt - 20);
    }
    const float tx = ax + kArt + 32, tw = x1 - kPad - tx;
    ui.TextFit(kit::Weight::ExtraBold, 36, tx, ay - 4, pal.text, title, tw);

    if (g.board) { // place, VR, races: label over value, side by side at the picture's bottom
        const core::online::GameStats &b = *g.board;
        struct Block {
            std::string label, value, unit;
            uint32_t colour;
        };
        std::vector<Block> blocks = {{Fill(text_, "profile.place"), "#" + std::to_string(b.rank), Fill(text_, "profile.place.of", {{"count", Thousands(b.of)}}),
                                      Mix(accent, pal.text, 0.35f)},
                                     {Fill(text_, "profile.vr"), Thousands(b.vr), "", pal.text}};
        if (b.races >= 0) blocks.push_back({Fill(text_, "profile.races"), Thousands(b.races), "", pal.text});
        float bx = tx;
        const float by = ay + kArt - 92;
        for (const Block &k : blocks) {
            const float lw = ui.TextWidth(kit::Weight::Bold, 19, k.label), vw = ui.TextWidth(kit::Weight::ExtraBold, 48, k.value);
            const float uw = k.unit.empty() ? 0 : ui.TextWidth(kit::Weight::SemiBold, 22, k.unit) + 10;
            if (bx + std::max(lw, vw + uw) > x1 - kPad) break;
            ui.Text(kit::Weight::Bold, 19, bx, by, pal.text_faint, k.label);
            ui.Text(kit::Weight::ExtraBold, 48, bx, by + 26, k.colour, k.value);
            if (!k.unit.empty()) ui.Text(kit::Weight::SemiBold, 22, bx + vw + 10, by + 26 + 48 * kit::kLine - 22 * kit::kLine - 6, pal.text_muted, k.unit);
            bx += std::max(lw, vw + uw) + 56;
        }
    }
    if (!g.ranked) return;
    if (!g.board) { // a ranked game alone: Ranked Match and its month under the name
        std::string month;
        for (const RankedMode &mode : g.ranked->modes)
            if (mode.current) month = mode.current->month;
        ui.Text(kit::Weight::Bold, 21, tx, ay + 56, Mix(accent, pal.text, 0.35f), Fill(text_, "game.board.ranked"));
        if (!month.empty()) ui.TextFit(kit::Weight::ExtraBold, 40, tx, ay + 88, pal.text, MonthName(month), tw);
    }
    float my = ay + kArt + 20;
    for (const RankedMode &mode : g.ranked->modes) my += RankedRow(ui, mode, x0 + kPad, my, x1 - kPad);
}

// A ranked mode: its name and rackets at the left; this month's grade and points, place and record at the right, and
// the way to the next grade along its bottom. Not ranked this month: the last month played.
float ProfilePage::RankedRow(kit::Ui &ui, const RankedMode &mode, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = kModeRow;
    ui.RectFill(x0, y, x1, y + h, WithAlpha(pal.surface_alt, 0.85f), 16);
    const float right = x1 - 22, half = (x1 - x0) * 0.45f;
    ui.TextFit(kit::Weight::ExtraBold, 26, x0 + 22, y + 10, pal.text, mode.name, half);
    if (!mode.rackets.empty()) ui.TextFit(kit::Weight::Regular, 19, x0 + 22, y + 48, pal.text_faint, mode.rackets, half);
    if (const auto &c = mode.current) {
        const std::string points = Thousands(c->points);
        const float pw = ui.TextWidth(kit::Weight::ExtraBold, 30, points);
        ui.Text(kit::Weight::ExtraBold, 30, right - pw, y + 6, pal.text, points);
        if (!c->grade.empty()) {
            const float gw = std::max(22 * 1.5f * 1.3f, ui.TextWidth(kit::Weight::ExtraBold, 22, c->grade) + 22);
            cards::DrawGrade(ui, c->grade, right - pw - 16 - gw, y + 6 + 30 * kit::kLine / 2, 22);
        }
        std::string line = c->of > 0 ? "#" + std::to_string(c->rank) + " " + Fill(text_, "profile.place.of", {{"count", Thousands(c->of)}}) : "";
        const std::string record = Fill(text_, "game.board.record", {{"wins", std::to_string(c->wins)}, {"losses", std::to_string(c->losses)}});
        line += (line.empty() ? "" : " \xC2\xB7 ") + record;
        const float lw = std::min(ui.TextWidth(kit::Weight::Regular, 20, line), x1 - x0 - half - 60);
        ui.TextFit(kit::Weight::Regular, 20, right - lw, y + 48, pal.text_muted, line, lw + 1);
        if (c->progress >= 0) { // toward the next grade
            const float bx0 = x0 + 22, bx1 = x0 + 22 + half, share = std::clamp(c->progress, 0.0f, 1.0f);
            ui.RectFill(bx0, y + h - 9, bx1, y + h - 4, Mix(pal.surface_alt, pal.text, 0.1f), 3);
            if (share > 0) ui.RectFill(bx0, y + h - 9, std::max(bx0 + 6, bx0 + (bx1 - bx0) * share), y + h - 4, cards::GradeHue(c->grade), 3);
        }
    } else {
        const std::string none = Fill(text_, "profile.ranked.none");
        const float nw = ui.TextWidth(kit::Weight::SemiBold, 24, none);
        ui.Text(kit::Weight::SemiBold, 24, right - nw, y + 10, pal.text_muted, none);
        if (!mode.history.empty()) {
            const auto &last = mode.history.front();
            const std::string line = Fill(text_, "profile.ranked.last", {{"month", MonthName(last.month)}, {"grade", last.grade}, {"points", Thousands(last.points)}});
            const float lw = std::min(ui.TextWidth(kit::Weight::Regular, 20, line), x1 - x0 - half - 60);
            ui.TextFit(kit::Weight::Regular, 20, right - lw, y + 48, pal.text_faint, line, lw + 1);
        }
    }
    return h + kModeGap;
}

// Their friends as cards (a face, the gamertag, and in the player's own list what each does), each opening its profile.
float ProfilePage::Friends(kit::Ui &ui, const Profile &p, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    y += ui.Section(Fill(text_, "profile.friends"), x0, y, x1, 20);
    if (!p.friends_visible) return y + ui.Note(Fill(text_, "profile.friends.hidden", {{"name", p.name}}), x0, y + 6, x1) + 30 - top;
    if (p.friends.empty()) return y + ui.Note(Fill(text_, "profile.friends.none"), x0, y + 6, x1) + 30 - top;
    const float gap = 20, h = 104;
    const size_t cols = std::max<size_t>(1, static_cast<size_t>((x1 - x0 + gap) / (380 + gap)));
    const float w = (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    ui.BeginGroup("profile.friends");
    for (size_t i = 0; i < p.friends.size(); ++i) {
        const ProfileFriend &f = p.friends[i];
        const float fx = x0 + static_cast<float>(i % cols) * (w + gap), fy = y + static_cast<float>(i / cols) * (h + gap);
        const kit::Rect r{fx, fy, fx + w, fy + h};
        if (cards::Card(ui, "profile.friend." + f.name, r, pal.surface, WithAlpha(pal.rule, 1), 20).activated) Open(f.name);
        kit::Art face;
        face.avatar = true;
        face.round = true;
        face.name = f.name;
        face.image = pictures_.Avatar(f.avatar).id;
        const float d = 64, ax = fx + 20, ay = fy + (h - d) / 2;
        ui.DrawArt(face, ax, ay, d);
        // what they do: only the player's own list says
        std::string doing;
        uint32_t dot = 0;
        if (f.state == "playing") {
            doing = f.game_name.empty() ? Fill(text_, "friends.playing.unknown") : Fill(text_, "friends.playing", {{"game", f.game_name}});
            dot = pal.good;
        } else if (f.state == "online") {
            doing = Fill(text_, "friends.state.online");
            dot = pal.accent;
        } else if (f.state == "offline") {
            doing = Fill(text_, "friends.state.offline");
        }
        if (dot) {
            ui.Disc(ax + d - 8, ay + d - 8, 11, pal.surface);
            ui.Disc(ax + d - 8, ay + d - 8, 7, dot);
        }
        const float tx = ax + d + 18, tw = fx + w - 20 - tx;
        if (doing.empty()) {
            ui.TextFit(kit::Weight::ExtraBold, 28, tx, fy + (h - 28 * kit::kLine) / 2, pal.text, f.name, tw);
        } else {
            ui.TextFit(kit::Weight::ExtraBold, 28, tx, fy + 16, pal.text, f.name, tw);
            ui.TextFit(kit::Weight::Regular, 21, tx, fy + 58, dot == pal.good ? Mix(pal.good, pal.text, 0.3f) : pal.text_muted, doing, tw);
        }
    }
    ui.EndGroup();
    const size_t rows = (p.friends.size() + cols - 1) / cols;
    return y + static_cast<float>(rows) * (h + gap) + 20 - top;
}

} // namespace infinity::ui
