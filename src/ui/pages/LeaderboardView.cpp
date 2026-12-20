#include "ui/pages/LeaderboardView.h"

#include <algorithm>
#include <ctime>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/GameCommunityView.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using cards::Mix;
using cards::WithAlpha;
using core::online::TrackRecord;
using core::online::TracksSnapshot;

namespace {

constexpr float kColumnGap = 44;            // between the board and the categories
constexpr float kOption = 92, kOptionGap = 10;
constexpr float kTrack = 84, kTrackGap = 10;

} // namespace

std::vector<LeaderboardView::Category> LeaderboardView::Categories(const core::games::InfinityProfile &game) {
    std::vector<Category> out = {{"global", "globe", "game.board.global"},
                                 {"season", "trophy", "game.board.season", true},
                                 {"championships", "flag", "game.tab.championships", true},
                                 {"events", "star", "game.tab.events", true}};
    if (game.track_records) out.push_back({"tracks", "clock", "game.board.tracks"});
    return out;
}

float LeaderboardView::Draw(kit::Ui &ui, const core::games::InfinityProfile &game, const core::online::CommunitySnapshot &c, uint32_t accent,
                            std::string *scope, float x0, float y, float x1) {
    const std::vector<Category> categories = Categories(game);
    auto shown = std::find_if(categories.begin(), categories.end(), [&](const Category &k) { return k.id == category_; });
    if (shown == categories.end()) shown = categories.begin();
    const float side = std::clamp((x1 - x0) * 0.26f, 320.0f, 460.0f), px0 = x1 - side, bx1 = px0 - kColumnGap;

    float board = 0;
    if (shown->soon) board = Soon(ui, shown->icon, shown->label, accent, x0, y, bx1);
    else if (shown->id == "tracks") board = Tracks(ui, game, c.board && c.board->me ? c.board->me->name : "", accent, x0, y, bx1);
    else board = global_.Board(ui, c, accent, scope, x0, y, bx1);

    // the categories follow the scroll, down to the board's end
    const float picker = static_cast<float>(categories.size()) * (kOption + kOptionGap) - kOptionGap;
    const float top = std::clamp(32.0f, y, std::max(y, y + board - picker));
    return std::max(board, top - y + Picker(ui, categories, shown->id, accent, px0, top, x1));
}

float LeaderboardView::Picker(kit::Ui &ui, const std::vector<Category> &categories, const std::string &shown, uint32_t accent, float x0, float y,
                              float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    ui.BeginGroup("game.board.categories");
    for (const Category &k : categories) {
        const bool on = k.id == shown;
        const kit::Rect r{x0, y, x1, y + kOption};
        if (cards::Card(ui, "game.board.category." + k.id, r, on ? Mix(pal.surface, accent, 0.14f) : pal.surface_alt,
                        on ? WithAlpha(accent, 0.8f) : WithAlpha(pal.rule, 1), 18)
                .activated)
            category_ = k.id;
        ui.Icon(k.icon, x0 + 24, y + (kOption - 38) / 2, 38, on ? Mix(accent, pal.text, 0.2f) : pal.text_muted, 2.2f);
        const float tx = x0 + 24 + 38 + 20, tw = x1 - 20 - tx;
        ui.TextFit(kit::Weight::Bold, 26, tx, k.soon ? y + 14 : y + (kOption - 26 * kit::kLine) / 2, on ? pal.text : pal.text_muted, Fill(text_, k.label), tw);
        if (k.soon) ui.TextFit(kit::Weight::Regular, 20, tx, y + 50, pal.text_faint, Fill(text_, "game.tab.soon"), tw);
        y += kOption + kOptionGap;
    }
    ui.EndGroup();
    return y - kOptionGap - top;
}

float LeaderboardView::Soon(kit::Ui &ui, const std::string &icon, const std::string &label, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 300, cx = (x0 + x1) / 2, width = x1 - x0 - 80;
    ui.RectFill(x0, y, x1, y + h, Mix(pal.surface, accent, 0.08f), 26);
    ui.RectLine(x0, y, x1, y + h, WithAlpha(accent, 0.35f), 26, 1.5f);
    ui.Icon(icon, cx - 36, y + 48, 72, Mix(accent, pal.text, 0.2f), 2.4f);
    const std::string title = Fill(text_, label), soon = Fill(text_, "game.tab.soon");
    const float tw = std::min(ui.TextWidth(kit::Weight::ExtraBold, 40, title), width);
    ui.TextFit(kit::Weight::ExtraBold, 40, cx - tw / 2, y + 140, pal.text, title, width);
    const float sw = std::min(ui.TextWidth(kit::Weight::Regular, 26, soon), width);
    ui.TextFit(kit::Weight::Regular, 26, cx - sw / 2, y + 140 + 40 * kit::kLine + 12, pal.text_muted, soon, width);
    return h;
}

float LeaderboardView::Message(kit::Ui &ui, const std::string &text, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 150, width = x1 - x0 - 80;
    ui.RectFill(x0, y, x1, y + h, WithAlpha(pal.surface_alt, 0.5f), 22);
    ui.RectLine(x0, y, x1, y + h, pal.rule, 22, 1.5f);
    const float tw = std::min(ui.TextWidth(kit::Weight::SemiBold, 28, text), width);
    ui.TextFit(kit::Weight::SemiBold, 28, (x0 + x1 - tw) / 2, y + (h - 28 * kit::kLine) / 2, pal.text_muted, text, width);
    return h;
}

float LeaderboardView::Tracks(kit::Ui &ui, const core::games::InfinityProfile &game, const std::string &me, uint32_t accent, float x0, float y,
                              float x1) {
    const TracksSnapshot s = community_.Tracks(game.server_game);
    using State = TracksSnapshot::State;
    if (s.state == State::Loading) return Message(ui, Fill(text_, "game.community.loading"), x0, y, x1);
    if (s.state == State::Offline) return Message(ui, Fill(text_, "game.community.offline"), x0, y, x1);
    if (s.state == State::Soon || s.board.tracks.empty()) return Soon(ui, "clock", "game.board.tracks", accent, x0, y, x1);
    const float top = y;
    ui.BeginGroup("game.board.tracks");
    for (size_t i = 0; i < s.board.tracks.size(); ++i) {
        const TrackRecord &t = s.board.tracks[i];
        y += Track(ui, t, i, !t.holder.empty() && t.holder == me, accent, x0, y, x1) + kTrackGap;
    }
    ui.EndGroup();
    const auto &pal = ui.theme.pal;
    const std::string updated = UpdatedHourly(text_, s.board.at, static_cast<int64_t>(std::time(nullptr)));
    ui.Text(kit::Weight::Regular, 22, (x0 + x1 - ui.TextWidth(kit::Weight::Regular, 22, updated)) / 2, y + 10, pal.text_faint, updated);
    return y + 10 + 22 * kit::kLine + 10 - top;
}

// A track: its name, who holds the record and their time, or that nobody has set one.
float LeaderboardView::Track(kit::Ui &ui, const TrackRecord &t, size_t index, bool mine, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const bool set = t.msec > 0, open = set && !t.holder.empty() && on_player;
    const kit::Rect r{x0, y, x1, y + kTrack};
    if (cards::Card(ui, "game.board.track." + std::to_string(index), r, mine ? Mix(pal.surface, accent, 0.12f) : pal.surface_alt,
                    mine ? WithAlpha(accent, 0.8f) : 0, 18, open ? 0u : kit::kStopInert)
            .activated &&
        open)
        on_player(t.holder);
    const float w = x1 - x0, name_w = w * 0.44f, holder_x = x0 + 28 + name_w + 24, right = x1 - 28;
    auto middle = [&](float em) { return y + (kTrack - em * kit::kLine) / 2; };
    ui.TextFit(kit::Weight::Bold, 28, x0 + 28, middle(28), set ? pal.text : pal.text_muted, t.name, name_w);
    if (!set) {
        const std::string none = Fill(text_, "game.board.tracks.none");
        const float nw = std::min(ui.TextWidth(kit::Weight::Regular, 24, none), right - holder_x);
        ui.TextFit(kit::Weight::Regular, 24, right - nw, middle(24), pal.text_faint, none, right - holder_x);
        return kTrack;
    }
    const std::string time = core::online::RaceTime(t.msec);
    const float tw = ui.TextWidth(kit::Weight::ExtraBold, 30, time);
    ui.Text(kit::Weight::ExtraBold, 30, right - tw, middle(30), pal.text, time);
    if (t.holder.empty()) return kTrack;
    kit::Art face;
    face.avatar = face.round = true;
    face.name = t.holder;
    face.image = pictures_.Avatar(t.avatar).id;
    ui.DrawArt(face, holder_x, y + (kTrack - 48) / 2, 48);
    ui.TextFit(kit::Weight::SemiBold, 26, holder_x + 48 + 16, middle(26), pal.text_muted, t.holder, right - tw - 24 - (holder_x + 64));
    return kTrack;
}

} // namespace infinity::ui