#include "ui/pages/ArtPicker.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"
#include "ui/pages/Toolbar.h"

namespace infinity::ui {

using cards::Mix;
using cards::WithAlpha;
using core::games::ArtGames;
using core::games::ArtPart;
using core::games::ArtPicture;
using core::games::ArtPictures;
using core::games::ArtState;
using core::games::kArtParts;

namespace {

constexpr const char *kSearch = "art.search";
constexpr uint64_t kTypingMs = 450; // the search begins when the typing rests this long
constexpr int kParts = static_cast<int>(std::size(kArtParts));
constexpr const char *kIcons[] = {"card", "stop", "monitor", "star"};

struct Shape {
    int columns;
    float tall; // of its width
};
Shape ShapeOf(ArtPart part) {
    switch (part) {
    case ArtPart::Cover: return {7, 1.5f};
    case ArtPart::Square: return {6, 1};
    case ArtPart::Hero: return {3, 620.0f / 1920};
    case ArtPart::Logo: break;
    }
    return {4, 0.5f};
}

std::string Trimmed(const std::string &s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

} // namespace

void ArtPicker::Open(ArtPart part, const std::string &name) {
    open_ = true;
    if (name != name_ || search_.empty()) {
        name_ = name, search_ = typed_ = Trimmed(name).substr(0, 60);
        game_ = 0;
        source_.Search(search_);
    }
    Show(part);
    if (search_.empty()) focus_ = kSearch;
}

void ArtPicker::Show(ArtPart part) {
    part_ = static_cast<int>(std::find(std::begin(kArtParts), std::end(kArtParts), part) - std::begin(kArtParts));
    focus_ = std::string("art.part.") + core::games::ArtPartName(part);
}

void ArtPicker::Close() {
    open_ = false;
    pictures_.LetPreviewsGo();
}

void ArtPicker::Forget() {
    name_.clear(), search_.clear(), typed_.clear();
    game_ = 0;
}

void ArtPicker::Look(int game, int page) {
    game_ = game, page_ = page;
    source_.Look(game, kArtParts[part_], page);
}

void ArtPicker::Follow(kit::Ui &ui) {
    std::string now = search_;
    if (const kit::KeyboardResult live = ui.PollKeyboard(kSearch); live.state == kit::KeyboardResult::Open) now = live.text;
    now = Trimmed(now);
    if (now != typed_) typed_ = now, typed_at_ = ui.Now();
    if (typed_ != source_.Found().search) {
        ui.Move(); // it waits for the typing
        if (ui.Now() - typed_at_ >= kTypingMs) source_.Search(typed_), game_ = 0;
        return;
    }
    const ArtGames found = source_.Found();
    if (found.state != ArtState::Ready) return;
    const bool there = std::any_of(found.games.begin(), found.games.end(), [&](const auto &g) { return g.id == game_; });
    if (!there) Look(found.games.empty() ? 0 : found.games.front().id, 0);
    else if (source_.Pictures().game != game_ || source_.Pictures().part != kArtParts[part_]) Look(game_, 0);
}

std::optional<ArtPicker::Choice> ArtPicker::Frame(kit::Ui &ui, const std::map<ArtPart, bool> &has, const std::map<ArtPart, int> &chosen, std::vector<kit::Hint> &hints) {
    const auto &m = ui.theme.m;
    const auto &pal = ui.theme.pal;
    const float x0 = 160, x1 = ui.W() - 160, bottom = ui.H() - m.hint_bar;
    float y = m.header + 16;
    ui.PageHeader("search", name_.empty() ? Fill(text_, "own.art.search") : Fill(text_, "own.art.title", {{"game", name_}}));
    hints = {{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}};
    if (!source_.Available()) {
        ui.Note(Fill(text_, "own.art.unavailable"), x0, y + 20, x1, pal.warn);
        return std::nullopt;
    }
    if (!focus_.empty()) ui.SetFocus(std::exchange(focus_, {}));
    std::optional<Choice> choice;
    kit::TextSpec search;
    search.id = kSearch;
    search.label = search.title = Fill(text_, "own.art.search");
    search.placeholder = Fill(text_, "add.search.placeholder");
    search.max_length = 60;
    if (toolbar::SearchField(ui, search, &search_, x0, y, x1).changed) search_ = Trimmed(search_);
    y += toolbar::kHeight + 22;
    Follow(ui);

    const ArtGames found = source_.Found();
    if (found.state == ArtState::Ready && !found.games.empty()) y += Games(ui, found, x0, y, x1);

    // the kinds, and taking away the one there is
    std::vector<toolbar::SubTab> tabs;
    for (int i = 0; i < kParts; ++i) {
        const std::string name = core::games::ArtPartName(kArtParts[i]);
        const bool set = has.contains(kArtParts[i]) && has.at(kArtParts[i]);
        tabs.push_back({"art.part." + name, set ? "check" : kIcons[i], Fill(text_, "own.part." + name)});
    }
    if (!ui.AnyModal() && !ui.KeyboardOpen() && (ui.Pressed(kit::Pad::LB) || ui.Pressed(kit::Pad::RB))) {
        part_ = (part_ + (ui.Pressed(kit::Pad::RB) ? 1 : kParts - 1)) % kParts;
        ui.SetFocus(tabs[static_cast<size_t>(part_)].id);
    }
    const ArtPart part = kArtParts[part_];
    if (has.contains(part) && has.at(part)) {
        const kit::ButtonSpec none = toolbar::Small("art.none", "trash", Fill(text_, "own.art.clear"));
        if (ui.Button(none, x1 - ui.ButtonWidth(none), y - 4).activated) choice = Choice{part, std::nullopt};
    }
    y += toolbar::SubTabs(ui, "art.parts", tabs, &part_, pal.accent, x0, y);

    const ArtPictures shown = source_.Pictures();
    const bool current = shown.game == game_ && shown.part == kArtParts[part_] && game_ != 0;
    const std::string key = "art.grid." + std::to_string(game_) + "." + std::to_string(part_) + "." + std::to_string(page_);
    const float off = ui.BeginScroll(key, kit::Rect{x0 - 40, y, x1 + 40, bottom});
    const float top = y + 14 - off;
    float h = 0;
    if (found.state == ArtState::Failed) Trouble(ui, found.error, x0, top, x1), h = 220;
    else if (typed_.empty()) h = 0; // the field above says what it is for
    else if (found.state == ArtState::Ready && found.search == typed_ && found.games.empty()) h = ui.Note(Fill(text_, "own.art.no_game", {{"search", found.search}}), x0, top, x1);
    else if (current && shown.state == ArtState::Failed) Trouble(ui, shown.error, x0, top, x1), h = 220;
    else if (!current || shown.state != ArtState::Ready) ui.Spinner((x0 + x1) / 2, top + 120), h = 260;
    else {
        const auto had = chosen.find(part);
        if (const auto picked = Grid(ui, shown, had == chosen.end() ? 0 : had->second, x0, top, x1, y, bottom, &h)) choice = Choice{part, picked};
    }
    ui.EndScroll(h + 60);
    return choice;
}

float ArtPicker::Games(kit::Ui &ui, const ArtGames &found, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 50, em = 23, pad = 24;
    const kit::Rect line{x0 - 14, y, x1 + 14, y + h};
    const float start = line.x0 + 14 - ui.BeginStrip("art.games", line, 14);
    float x = start;
    std::string shown;
    kit::Rect shown_at;
    ui.BeginGroup("art.games");
    for (const core::games::ArtGame &g : found.games) {
        const std::string label = g.name + (g.year ? " (" + std::to_string(g.year) + ")" : "");
        const float w = std::min(520.0f, ui.TextWidth(kit::Weight::SemiBold, em, label) + 2 * pad);
        const kit::Rect r{x, y, x + w, y + h};
        const bool on = g.id == game_;
        if (on) shown = std::to_string(g.id), shown_at = r;
        const kit::Reply reply = cards::Card(ui, "art.game." + std::to_string(g.id), r, on ? Mix(pal.surface, pal.accent, 0.22f) : pal.surface, on ? WithAlpha(pal.accent, 0.7f) : WithAlpha(pal.rule, 1), h / 2);
        if (reply.activated && !on) Look(g.id, 0);
        ui.TextFit(kit::Weight::SemiBold, em, x + pad, y + (h - em * kit::kLine) / 2, on ? pal.text : pal.text_muted, label, w - 2 * pad + 2);
        x += w + 12;
    }
    ui.EndGroup();
    ui.EndStrip(x - 12 - start + 28, shown, shown_at);
    return h + 24;
}

void ArtPicker::Trouble(kit::Ui &ui, const std::string &error, float x0, float y, float x1) {
    y += ui.Note(Fill(text_, error == "key" ? "own.art.unavailable" : "own.art.error." + error), x0, y, x1, ui.theme.pal.bad) + 20;
    if (error == "key") return;
    kit::ButtonSpec again;
    again.id = "art.again";
    again.icon = "refresh";
    again.label = Fill(text_, "mods.try_again");
    if (!ui.Button(again, x0, y).activated) return;
    if (source_.Found().state == ArtState::Failed) source_.Search(typed_), game_ = 0;
    else Look(game_, page_);
}

std::optional<ArtPicture> ArtPicker::Grid(kit::Ui &ui, const ArtPictures &shown, int chosen, float x0, float y, float x1, float top, float bottom, float *height) {
    const auto &pal = ui.theme.pal;
    std::optional<ArtPicture> picked;
    const float begin = y;
    if (shown.pictures.empty()) y += ui.Note(Fill(text_, "own.art.none"), x0, y, x1) + 20;
    const auto [cols, tall] = ShapeOf(shown.part);
    const float gap = 26, cw = (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols), ih = cw * tall, foot = 40, ch = ih + foot;
    int n = 0;
    for (const ArtPicture &p : shown.pictures) {
        const float cx = x0 + static_cast<float>(n % cols) * (cw + gap), cy = y + static_cast<float>(n / cols) * (ch + gap);
        ++n;
        const kit::Rect r{cx, cy, cx + cw, cy + ih};
        const bool on = p.id == chosen;
        const kit::Reply reply = cards::Card(ui, "art.picture." + std::to_string(p.id), r, Mix(pal.surface_alt, pal.text, 0.05f), on ? pal.accent : 0, 14);
        if (reply.activated) picked = p;
        if (r.y1 < top - 200 || r.y0 > bottom + 200) continue; // no memory for what is not near the page
        if (const Picture shot = pictures_.Preview(p.thumb)) {
            if (shown.part == ArtPart::Logo) { // whole, on the card
                const float pad = 18, k = std::min((cw - 2 * pad) / shot.w, (ih - 2 * pad) / shot.h), w = shot.w * k, h = shot.h * k;
                ui.Image(shot.id, shot.w, shot.h, cx + (cw - w) / 2, cy + (ih - h) / 2, cx + (cw + w) / 2, cy + (ih + h) / 2);
            } else ui.Image(shot.id, shot.w, shot.h, r.x0, r.y0, r.x1, r.y1, 14);
        }
        if (on) {
            ui.RectLine(r.x0, r.y0, r.x1, r.y1, pal.accent, 14, 5);
            ui.Disc(r.x1 - 28, r.y0 + 28, 20, pal.accent);
            ui.Icon("check", r.x1 - 41, r.y0 + 15, 26, pal.on_accent, 3);
        }
        if (!p.author.empty()) ui.TextFit(kit::Weight::Regular, 20, cx + 4, r.y1 + 8, pal.text_faint, Fill(text_, "mods.by", {{"author", p.author}}), cw - 8);
    }
    y += static_cast<float>((n + cols - 1) / cols) * (ch + gap);
    if (shown.pages > 1) {
        kit::ButtonSpec prev;
        prev.id = "art.prev", prev.icon = "chevronLeft", prev.label = Fill(text_, "mods.page.prev"), prev.min_width = 220;
        prev.enabled = shown.page > 0;
        kit::ButtonSpec next = prev;
        next.id = "art.next", next.icon = "chevronRight", next.label = Fill(text_, "mods.page.next");
        next.enabled = shown.page + 1 < shown.pages;
        const bool back = ui.Button(prev, x0, y).activated, on = ui.Button(next, x1 - ui.ButtonWidth(next), y).activated;
        const std::string at = Fill(text_, "mods.page", {{"page", std::to_string(shown.page + 1)}, {"pages", std::to_string(shown.pages)}});
        const float em = ui.theme.type.body;
        ui.Text(kit::Weight::SemiBold, em, (x0 + x1 - ui.TextWidth(kit::Weight::SemiBold, em, at)) / 2, y + (prev.height - em * kit::kLine) / 2, pal.text_muted, at);
        if ((back && prev.enabled) || (on && next.enabled)) Look(game_, shown.page + (back ? -1 : 1));
        y += prev.height + 20;
    }
    y += ui.Note(Fill(text_, "own.art.caption"), x0, y, x1);
    *height = y - begin;
    return picked;
}

} // namespace infinity::ui
