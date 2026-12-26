#include "ui/pages/NewGameView.h"

#include <algorithm>
#include <cmath>

#include "core/games/SettingText.h"
#include "ui/pages/Cards.h"
#include "ui/pages/ModPicker.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

constexpr const char *kLayer = "newgame";
constexpr float kPi = 3.14159265f;
constexpr float kLeave = 180; // ms a game's content takes to go

// Past its end and back: what pops into place.
float EaseOutBack(float t) {
    const float u = kit::Clamp01(t) - 1;
    return 1 + 2.4f * u * u * u + 1.4f * u * u;
}

// -1..1 every period milliseconds.
float Wave(uint64_t now, uint64_t period, float phase = 0) {
    return std::sin((static_cast<float>(now % period) / static_cast<float>(period) + phase) * 2 * kPi);
}

// 0..1, always the same for a seed.
float Chance(uint32_t seed) {
    seed = (seed ^ 61) ^ (seed >> 16);
    seed *= 9;
    seed ^= seed >> 4;
    seed *= 0x27d4eb2d;
    seed ^= seed >> 15;
    return static_cast<float>(seed % 10000) / 10000;
}

// Specks of light rising in r, each on its own way.
void Specks(kit::Ui &ui, const kit::Rect &r, uint32_t accent, float alpha) {
    for (uint32_t i = 0; i < 30; ++i) {
        const uint64_t life = 5000 + static_cast<uint64_t>(Chance(i * 7 + 1) * 5000);
        const float t = static_cast<float>((ui.Now() + static_cast<uint64_t>(Chance(i * 7 + 2) * 10000)) % life) / static_cast<float>(life);
        const float x = r.x0 + r.W() * Chance(i * 7 + 3) + 22 * std::sin(t * 2 * kPi + static_cast<float>(i)), y = r.y1 + 10 - (r.H() * 0.95f) * t;
        const float a = alpha * std::sin(t * kPi) * (0.35f + 0.5f * Chance(i * 7 + 4));
        const uint32_t colour = i % 3 ? 0xFFFFFFFF : cards::Mix(accent, 0xFFFFFFFF, 0.35f);
        if (i % 4 == 0) { // a star, twinkling
            const float size = 12 + 12 * Chance(i * 7 + 5);
            ui.IconFill("fill.star", x - size / 2, y - size / 2, size, colour, 0, a * (0.7f + 0.3f * Wave(ui.Now(), 900, Chance(i))));
        } else {
            const float size = 2 + 3 * Chance(i * 7 + 5);
            ui.Disc(x, y, size * 2.4f, colour, a * 0.22f);
            ui.Disc(x, y, size, colour, a);
        }
    }
}

// A band of light running over r every few seconds, slanted. Inside its edge: r's corners are round.
void Shine(kit::Ui &ui, const kit::Rect &art, uint64_t since) {
    const kit::Rect r{art.x0 + 8, art.y0 + 8, art.x1 - 8, art.y1 - 8};
    constexpr uint64_t kEvery = 4200, kFirst = 900;
    if (ui.Now() < since + kFirst) return;
    const float t = static_cast<float>((ui.Now() - since - kFirst) % kEvery) / 1000;
    if (t >= 1) return;
    const float band = r.W() * 0.22f, x = kit::Lerp(r.x0 - 2 * band, r.x1 + 2 * band, kit::Smooth(t));
    ImDrawList *dl = ui.DrawList();
    dl->PushClipRect(ui.P(r.x0, r.y0), ui.P(r.x1, r.y1), true);
    const int mark = ui.Mark();
    ui.RectSweep(x - band, r.y0, x, r.y1, 0x00FFFFFF, 0x52FFFFFF);
    ui.RectSweep(x, r.y0, x + band, r.y1, 0x52FFFFFF, 0x00FFFFFF);
    const float middle = (r.y0 + r.y1) / 2 * ui.Scale();
    for (int i = mark; i < dl->VtxBuffer.Size; ++i) dl->VtxBuffer[i].pos.x += (middle - dl->VtxBuffer[i].pos.y) * 0.35f;
    dl->PopClipRect();
}

} // namespace

NewGameView::NewGameView(INavigator &navigator, core::games::IGameService &games, core::games::INewGames &new_games,
                         const core::i18n::IGameTexts &game_texts, IGameArt &art, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), games_(games), new_games_(new_games), game_texts_(game_texts), art_(art), selection_(selection), text_(text) {}

void NewGameView::Offer(kit::Ui &ui) {
    if (IsOpen()) return;
    queue_.clear();
    at_ = 0;
    for (const std::string &id : new_games_.ToAnnounce()) {
        if (games_.Find(id)) new_games_.Announced(id); // on Home already (a Recomp Launcher install, taken in): they have it
        else if (games_.Catalog().Find(id)) queue_.push_back(id);
    }
    opened_ = shown_ = ui.Now();
    leaving_ = 0;
}

bool NewGameView::Back() {
    if (!IsOpen()) return false;
    answered_ = true;
    return true;
}

void NewGameView::NotNow() { new_games_.Announced(queue_[at_]); }

// The others are marked there too: nothing more to announce.
void NewGameView::TakeMeThere() {
    selection_.add_game = queue_[at_];
    for (const std::string &id : queue_) new_games_.Announced(id);
    queue_.clear();
    navigator_.Push("addgame");
}

void NewGameView::Frame(kit::Ui &ui) {
    if (!IsOpen()) return;
    const uint64_t now = ui.Now();
    const bool last = at_ + 1 == queue_.size();
    if (leaving_ && now >= leaving_ + static_cast<uint64_t>(kLeave)) { // gone: the next one, or none
        ++at_, leaving_ = 0, shown_ = now;
        if (!IsOpen()) return;
    }
    if (ui.LayerDismissed(kLayer)) answered_ = true;

    const auto &pal = ui.theme.pal;
    const auto &m = ui.theme.m;
    const float w = std::min(1440.0f, ui.W() - 2 * m.margin), x0 = (ui.W() - w) / 2, x1 = x0 + w, split = x0 + w * 0.46f;
    const float out = leaving_ ? kit::Progress(now, leaving_, kLeave) : 0, closing = last ? out : 0; // the last one takes the column with it
    const float come = kit::EaseOutCubic(kit::Progress(now, opened_, 420)), alpha = kit::Progress(now, opened_, 240) * (1 - closing);
    ui.RectFill(0, 0, ui.W(), ui.H(), pal.dim, 0, alpha);
    ui.BeginLayer(kLayer, kit::Rect{x0, 0, x1, ui.H()}, true);
    const int mark = ui.Mark();
    const core::games::GameDescriptor &game = *games_.Catalog().Find(queue_[at_]);
    ui.Glow(x0, -200, x1, ui.H() + 200, 0, 80, game.infinity.accent, 0.3f); // at its sides
    ui.RectFill(x0, 0, x1, ui.H(), pal.modal);
    const int content = ui.Mark();
    Picture(ui, game, {x0, 0, split, ui.H()});
    const float room = ui.H() - 2 * m.hint_bar, h = std::min(780.0f, room), top = (ui.H() - h) / 2; // the words in its middle
    Words(ui, game, {split + 44, top, x1 - 56, top + h});
    if (out > 0 && !last) ui.Shift(content, -50 * kit::EaseInCubic(out), 0, 1 - out);
    ui.HintRow({{kit::Pad::Back, Fill(text_, "whatsnew.update.later")}, {kit::Pad::Accept, Fill(text_, "hint.select")}}, x1 - 56, ui.H() - m.hint_bar / 2, 0.85f);
    if (come < 1 || alpha < 1) ui.Shift(mark, 0, 140 * (1 - come) + 50 * closing, alpha);
    ui.EndLayer();
    if (answered_ && !leaving_ && IsOpen()) {
        NotNow();
        leaving_ = now;
    }
    answered_ = false;
}

// Its cover, blurred, drifting slowly; rays and a glow of its colour turning behind its square art, which pops in and
// then floats there.
void NewGameView::Picture(kit::Ui &ui, const core::games::GameDescriptor &game, const kit::Rect &r) {
    const uint64_t now = ui.Now();
    const auto &pal = ui.theme.pal;
    const uint32_t accent = game.infinity.accent ? game.infinity.accent : pal.accent;
    const float cx = (r.x0 + r.x1) / 2, cy = (r.y0 + r.y1) / 2, lit = kit::Smooth(kit::Progress(now, shown_ + 150, 700));
    ImDrawList *dl = ui.DrawList();
    dl->PushClipRect(ui.P(r.x0, r.y0), ui.P(r.x1, r.y1), true);
    ui.RectFill(r.x0, r.y0, r.x1, r.y1, cards::Mix(0xFF0B0D1A, accent, 0.25f));
    if (const ui::Picture ground = art_.Get(game.Id(), ArtKind::Blurred)) {
        const float grow = 60 + 24 * Wave(now, 16000), dx = 22 * Wave(now, 21000, 0.2f), dy = 18 * Wave(now, 17000, 0.6f);
        ui.Image(ground.id, ground.w, ground.h, r.x0 - grow + dx, r.y0 - grow + dy, r.x1 + grow + dx, r.y1 + grow + dy);
    }
    ui.RectFill(r.x0, r.y0, r.x1, r.y1, 0x52060814);
    const float turn = static_cast<float>(now % 48000) / 48000 * 2 * kPi;
    ui.Rays(cx, cy, r.H() * 0.62f, 14, turn, cards::Mix(accent, 0xFFFFFFFF, 0.55f), 0.24f * lit);
    ui.Rays(cx, cy, r.H() * 0.5f, 10, -turn * 2, 0xFFFFFFFF, 0.1f * lit);

    const float size = std::min(r.W(), r.H()) * 0.68f, half = size / 2, radius = 26;
    const float breath = 0.5f + 0.5f * Wave(now, 3200);
    const float float_y = 7 * Wave(now, 5200);
    const float pop = kit::Progress(now, shown_ + 160, 560);
    const kit::Rect a{cx - half, cy - half + float_y, cx + half, cy + half + float_y};
    ui.Glow(cx, cy, cx, cy, 0, size * (0.95f + 0.07f * breath), accent, 0.55f * lit);                                     // a halo
    ui.Glow(a.x0, a.y0, a.x1, a.y1, radius, 84 + 34 * breath, accent, (0.7f + 0.3f * breath) * lit);                     // the art's own light
    if (const float burst = kit::Progress(now, shown_ + 420, 900); burst > 0 && burst < 1) {                               // as it lands
        const float e = kit::EaseOutCubic(burst), d = 200 * e;
        ui.RectLine(a.x0 - d, a.y0 - d, a.x1 + d, a.y1 + d, 0xFFFFFFFF, radius + d, 6 * (1 - burst) + 1, 0.5f * (1 - burst));
        ui.Glow(a.x0, a.y0, a.x1, a.y1, radius, 90 + 220 * e, accent, 0.9f * (1 - burst));
    }
    Specks(ui, r, accent, lit);

    const int mark = ui.Mark();
    ui::Picture square = art_.Get(game.Id(), ArtKind::Square);
    if (!square) square = art_.Get(game.Id(), ArtKind::Cover);
    if (square) {
        ui.Image(square.id, square.w, square.h, a.x0, a.y0, a.x1, a.y1, radius);
    } else {
        const kit::Gradient g = kit::TileGradient(game.infinity.tile_seed.empty() ? game.Id().c_str() : game.infinity.tile_seed.c_str());
        ui.RectGradient(a.x0, a.y0, a.x1, a.y1, g.from, g.to, radius);
        ui.Icon("play", cx - 60, cy - 60 + float_y, 120, 0xFFFFFFFF);
    }
    Shine(ui, a, shown_);
    ui.RectLine(a.x0, a.y0, a.x1, a.y1, 0x59FFFFFF, radius, 2.5f);
    if (pop < 1) {
        ui.ScaleAbout(mark, cx, cy + float_y, 0.55f + 0.45f * EaseOutBack(pop));
        ui.Shift(mark, 0, 60 * (1 - kit::EaseOutCubic(pop)), kit::Clamp01(pop * 2.5f));
    }
    dl->PopClipRect();
    ui.RectSweep(r.x1 - 90, r.y0, r.x1 + 1, r.y1, cards::WithAlpha(pal.modal, 0), pal.modal); // into the words' side
}

// The words, each part sliding in after the one above it.
void NewGameView::Words(kit::Ui &ui, const core::games::GameDescriptor &game, const kit::Rect &r) {
    const auto &pal = ui.theme.pal;
    int part = 0;
    const auto arrive = [&](int mark) {
        const float t = kit::EaseOutCubic(kit::Progress(ui.Now(), shown_ + 260 + 85 * static_cast<uint64_t>(part++), 420));
        if (t < 1) ui.Shift(mark, 46 * (1 - t), 0, t);
    };
    float y = r.y0;

    int mark = ui.Mark();
    const float pill = cards::NewPill(ui, Fill(text_, "add.new"), r.x0, y, 22);
    if (game.infinity.stage == core::games::GameStage::Beta) { // its online is still being made
        cards::Chip beta;
        beta.text = Fill(text_, "game.stage.beta");
        beta.dot = pal.warn;
        beta.height = 44;
        beta.em = 22;
        beta.weight = kit::Weight::Bold;
        cards::DrawChip(ui, beta, r.x0 + pill + 14, y);
    }
    if (queue_.size() > 1) {
        const std::string count = std::to_string(at_ + 1) + " / " + std::to_string(queue_.size());
        ui.Text(kit::Weight::SemiBold, 25, r.x1 - ui.TextWidth(kit::Weight::SemiBold, 25, count), y + (44 - 25 * kit::kLine) / 2, pal.text_muted, count);
    }
    arrive(mark);
    y += 44 + 24;
    mark = ui.Mark();
    y += ui.TextWrap(kit::Weight::ExtraBold, 42, r.x0, y, pal.text, Fill(text_, "newgame.title"), r.W(), 52) + 14;
    arrive(mark);
    mark = ui.Mark();
    y += ui.TextWrap(kit::Weight::SemiBold, 32, r.x0, y, pal.accent, game.Name(), r.W(), 42) + 14;
    arrive(mark);

    // from the bottom up: the buttons, then whose project it is
    kit::ButtonSpec take, later;
    take.id = "newgame.take", take.label = Fill(text_, "newgame.take"), take.kind = kit::ButtonKind::Primary, take.is_default = true;
    later.id = "newgame.later", later.label = Fill(text_, "whatsnew.update.later"), later.kind = kit::ButtonKind::Secondary;
    take.height = later.height = 80;
    const float gap = 20;
    if (ui.ButtonWidth(take) + gap + ui.ButtonWidth(later) > r.W()) take.min_width = later.min_width = 0, take.pad = later.pad = 30;
    const bool stacked = ui.ButtonWidth(take) + gap + ui.ButtonWidth(later) > r.W(); // a long language's
    if (stacked) take.width = later.width = r.W();
    const float buttons = r.y1 - (stacked ? 2 * take.height + gap : take.height);

    const core::games::Credit credit = core::games::CreditOf(game.infinity);
    std::string thanks = Fill(text_, "newgame.credits", {{"authors", credit.authors}});
    for (const core::games::ModOption &m : games_.ModsOf(game.Id()))
        if (m.in_use && !m.trusted) thanks = ModBy(text_, m); // the credits are its developer's own words
    const float inner = r.W() - 88 - 24;
    const size_t lines = std::max<size_t>(1, ui.Lines(kit::Weight::SemiBold, 25, thanks, inner).size());
    const float credits_h = 18 + 34 * static_cast<float>(lines) + 32 + 18, credits = buttons - 30 - credits_h;

    // what it is, in the room left (scrolled when it needs more)
    const auto own = game_texts_.For(game.Id());
    std::string about = game.infinity.about;
    if (own)
        if (const auto translated = own->Find(core::games::setting_keys::kAbout)) about = std::string(*translated);
    if (about.empty()) about = Fill(text_, "newgame.body", {{"game", game.Name()}});
    mark = ui.Mark();
    kit::ScrollSpec scroll;
    scroll.fade = 30;
    const float off = ui.BeginScroll("newgame.about." + game.Id(), kit::Rect{r.x0, y, r.x1, credits - 18}, scroll);
    ui.EndScroll(ui.TextWrap(kit::Weight::Regular, 28, r.x0, y - off, pal.text_muted, about, r.W() - 16, 41));
    arrive(mark);

    mark = ui.Mark();
    ui.RectFill(r.x0, credits, r.x1, credits + credits_h, pal.surface_alt, 16);
    ui.Icon("brand.github", r.x0 + 24, credits + (credits_h - 42) / 2, 42, pal.text);
    const float ty = credits + 18 + ui.TextWrap(kit::Weight::SemiBold, 25, r.x0 + 88, credits + 18, pal.text, thanks, inner, 34);
    ui.TextFit(kit::Weight::Regular, 22, r.x0 + 88, ty, pal.text_muted, "github.com/" + credit.repo, inner);
    arrive(mark);

    mark = ui.Mark();
    const bool go = ui.Button(take, r.x0, buttons).activated;
    if (ui.Button(later, stacked ? r.x0 : r.x0 + ui.ButtonWidth(take) + gap, stacked ? buttons + take.height + gap : buttons).activated) answered_ = true;
    arrive(mark);
    if (go && !leaving_) TakeMeThere();
}

} // namespace infinity::ui
