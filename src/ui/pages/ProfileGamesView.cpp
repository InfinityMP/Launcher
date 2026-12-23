#include "ui/pages/ProfileGamesView.h"

#include <algorithm>
#include <ctime>
#include <cctype>
#include <cstdlib>
#include <vector>

#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using cards::Mix;
using cards::Thousands;
using cards::WithAlpha;
using core::online::GameNumbers;
using core::online::RankedMode;

namespace {

constexpr float kPad = 28, kArt = 156;        // a card's padding and picture
constexpr float kRadius = 22, kGap = 24;      // a card's corners; between two cards
constexpr float kModeRow = 84, kModeGap = 10; // a ranked mode's row
constexpr float kBanner = 0.5f;               // the banner: the card's right half, fading in over most of it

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

const core::games::GameDescriptor *PortalGame(core::games::IGameService &games, const std::string &portal_game) {
    if (portal_game.empty()) return nullptr;
    for (const core::games::GameDescriptor &g : games.Catalog().All())
        if (g.infinity.server_game == portal_game) return &g;
    return nullptr;
}

void DrawPlace(kit::Ui &ui, const core::i18n::ITextCatalog &text, const core::online::GameStats &s, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    struct Block {
        std::string label, value, unit;
        uint32_t colour;
    };
    std::vector<Block> blocks;
    if (s.career && !s.career->places.empty()) { // from the game's own server: its first leaderboard, all its columns
        const core::online::CareerPlace &p = s.career->places.front();
        blocks = {{Fill(text, "profile.place"), "#" + std::to_string(p.place), Fill(text, "profile.place.of", {{"count", Thousands(p.of)}}),
                   Mix(accent, pal.text, 0.35f)}};
        for (size_t i = 0; i < p.columns.size() && i <= p.also.size(); ++i) {
            const core::online::BoardColumn &column = p.columns[i];
            blocks.push_back({column.title.empty() ? p.title : column.title, cards::Amount(i ? p.also[i - 1] : p.value, column.time), "", pal.text});
        }
    } else if (s.career) { // on none of them: the first things its server tells
        for (size_t i = 0; i < s.career->facts.size() && i < 3; ++i) {
            const core::online::CareerFact &f = s.career->facts[i];
            blocks.push_back({f.title, f.text.empty() ? cards::Amount(f.value, f.time) : f.text, "", pal.text});
        }
    } else if (s.mastery) { // a fighting game's: its place by mastery points, the points, the wins of the matches
        if (s.rank > 0)
            blocks = {{Fill(text, "profile.place"), "#" + std::to_string(s.rank), Fill(text, "profile.place.of", {{"count", Thousands(s.of)}}),
                       Mix(accent, pal.text, 0.35f)},
                      {Fill(text, "profile.points"), Thousands(s.mastery->points), "", pal.text},
                      {Fill(text, "profile.wins"), Thousands(s.mastery->wins), Fill(text, "profile.place.of", {{"count", Thousands(s.mastery->games)}}), pal.text}};
    } else if (s.rank > 0) // else no place yet: only times on its tracks
        blocks = {{Fill(text, "profile.place"), "#" + std::to_string(s.rank), Fill(text, "profile.place.of", {{"count", Thousands(s.of)}}),
                   Mix(accent, pal.text, 0.35f)},
                  {Fill(text, "profile.vr"), Thousands(s.vr), "", pal.text}};
    if (s.rank > 0 && s.races >= 0) blocks.push_back({Fill(text, "profile.races"), Thousands(s.races), "", pal.text});
    float bx = x0;
    for (const Block &k : blocks) {
        const float lw = ui.TextWidth(kit::Weight::Bold, 19, k.label), vw = ui.TextWidth(kit::Weight::ExtraBold, 48, k.value);
        const float uw = k.unit.empty() ? 0 : ui.TextWidth(kit::Weight::SemiBold, 22, k.unit) + 10;
        if (bx + std::max(lw, vw + uw) > x1) break;
        ui.Text(kit::Weight::Bold, 19, bx, y, pal.text_faint, k.label);
        ui.Text(kit::Weight::ExtraBold, 48, bx, y + 26, k.colour, k.value);
        if (!k.unit.empty()) ui.Text(kit::Weight::SemiBold, 22, bx + vw + 10, y + 26 + 48 * kit::kLine - 22 * kit::kLine - 6, pal.text_muted, k.unit);
        bx += std::max(lw, vw + uw) + 56;
    }
}

std::string ProfileGamesView::MonthName(const std::string &month) const {
    if (month.size() != 7 || month[4] != '-') return month;
    const int n = std::atoi(month.c_str() + 5);
    if (n < 1 || n > 12) return month;
    return Fill(text_, "game.board.month", {{"month", Fill(text_, "month." + std::to_string(n))}, {"year", month.substr(0, 4)}});
}

float ProfileGamesView::Draw(kit::Ui &ui, const core::online::Profile &p, float x0, float y, float x1) {
    const float top = y;
    player_ = p.relation == "owner" ? std::string() : p.name; // the player's own profile is kept under ""
    y += ui.Section(Fill(text_, "profile.games"), x0, y, x1, 10) + 18;
    const std::vector<GameNumbers> games = core::online::NumbersByGame(p);
    if (games.empty()) return y + ui.Note(Fill(text_, "profile.games.none", {{"name", p.name}}), x0, y + 6, x1) + 30 - top;
    ui.BeginGroup("profile.games");
    for (const GameNumbers &g : games) {
        const float h = CardHeight(g);
        Card(ui, g, x0, y, x1, h);
        y += h + kGap;
    }
    ui.EndGroup();
    const auto exported = [](const core::online::GameStats &s) { return !s.career; };
    if (std::any_of(p.stats.begin(), p.stats.end(), exported)) { // their places and times: as of the game servers' last hourly export
        int64_t at = 0;
        for (const core::online::GameStats &s : p.stats) at = std::max(at, s.at);
        ui.Text(kit::Weight::Regular, 20, x0 + 4, y, ui.theme.pal.text_faint, UpdatedHourly(text_, at, static_cast<int64_t>(std::time(nullptr))));
        y += 20 * kit::kLine + kGap;
    }
    return y - top;
}

float ProfileGamesView::CardHeight(const GameNumbers &g) const {
    const size_t modes = g.ranked ? g.ranked->modes.size() : 0;
    return kPad + kArt + (modes ? 20 + static_cast<float>(modes) * (kModeRow + kModeGap) - kModeGap : 0) + kPad;
}

// A game's card: its picture, its name, its leaderboard place with VR and races, a ranked game's modes under them, and
// its banner fading in at the right. A opens the player's stats or the game's leaderboard.
void ProfileGamesView::Card(kit::Ui &ui, const GameNumbers &g, float x0, float y, float x1, float height) {
    const auto &pal = ui.theme.pal;
    const core::games::GameDescriptor *game = PortalGame(games_, g.game);
    const uint32_t accent = game && game->infinity.accent ? game->infinity.accent : pal.accent;
    const bool on_home = game && games_.Find(game->Id());
    const kit::Rect r{x0, y, x1, y + height};
    const uint32_t fill = Mix(pal.surface, accent, 0.06f);
    const std::string id = "profile.game." + g.game;
    const bool stats = g.board && game && (g.board->career || game->infinity.track_records || game->infinity.mastery);
    const kit::Reply reply = cards::Card(ui, id, r, fill, WithAlpha(pal.rule, 1), kRadius, stats || on_home ? 0u : kit::kStopInert, false);
    if (reply.activated && stats) {
        selection_.player = player_, selection_.stats_game = g.game;
        navigator_.Push("playergame");
    } else if (reply.activated && on_home) {
        selection_.game_id = game->Id();
        selection_.tab = "board";
        navigator_.Push("game");
    }
    if (const ui::Picture hero = game ? art_.Get(game->Id(), ArtKind::Hero) : ui::Picture()) { // inside the outline
        const float bx0 = x0 + (x1 - x0) * (1 - kBanner), in = 2.5f;
        const bool dark = kit::Luminance(pal.background) < 0.3;
        ui.Image(hero.id, hero.w, hero.h, bx0, y + in, x1 - in, y + height - in, kRadius - in, dark ? 0.7f : 0.5f, ImDrawFlags_RoundCornersRight);
        ui.RectSweep(bx0 - 1, y + in, bx0 + (x1 - bx0) * 0.75f, y + height - in, fill, WithAlpha(fill, 0));
    }
    ui.HoverFill(id, x0, y, x1, y + height, kRadius); // over the picture too, the whole card alike
    const std::string title = g.title.empty() && game ? game->Name() : g.title;
    const float ax = x0 + kPad, ay = y + kPad;
    Thumb(ui, game, title, accent, ax, ay);
    const float tx = ax + kArt + 32, tw = x1 - kPad - tx;
    ui.TextFit(kit::Weight::ExtraBold, 36, tx, ay - 4, pal.text, title, tw);
    if (g.board) DrawPlace(ui, text_, *g.board, accent, tx, ay + kArt - 92, x1 - kPad);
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

void ProfileGamesView::Thumb(kit::Ui &ui, const core::games::GameDescriptor *game, const std::string &title, uint32_t accent, float x, float y) {
    if (const ui::Picture pic = game ? art_.Get(game->Id(), ArtKind::Square) : ui::Picture()) {
        ui.Image(pic.id, pic.w, pic.h, x, y, x + kArt, y + kArt, 18);
        return;
    }
    ui.RectGradient(x, y, x + kArt, y + kArt, accent, Mix(accent, 0xFF000000u, 0.45f), 18);
    const std::string initials = game && !game->infinity.short_name.empty() ? game->infinity.short_name : Initials(title);
    const float em = initials.size() > 2 ? 40 : 52;
    const float iw = std::min(ui.TextWidth(kit::Weight::ExtraBold, em, initials), kArt - 20);
    ui.TextFit(kit::Weight::ExtraBold, em, x + (kArt - iw) / 2, y + (kArt - em * kit::kLine) / 2, cards::OnColour(accent), initials, kArt - 20);
}

// A ranked mode: its name and rackets at the left; this month's grade and points, place and record at the right, and
// the way to the next grade along its bottom. Not ranked this month: the last month played.
float ProfileGamesView::RankedRow(kit::Ui &ui, const RankedMode &mode, float x0, float y, float x1) {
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

} // namespace infinity::ui
