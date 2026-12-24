#include "ui/pages/GetModsView.h"

#include <algorithm>
#include <format>

#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"
#include "ui/pages/Toolbar.h"

namespace infinity::ui {

using core::mods::ModCard;
using core::mods::ModDetail;
using core::mods::ModFile;
using core::mods::ModList;
using core::mods::ModSort;
using cards::Mix;
using cards::WithAlpha;

namespace {

constexpr const char *kDrawer = "getmods.mod";
constexpr const char *kConfirm = "getmods.confirm";
constexpr const char *kOrder = "getmods.order";
constexpr ModSort kSorts[] = {ModSort::Popular, ModSort::Newest, ModSort::Liked};

std::string Trimmed(const std::string &s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// "340 KB", "12.5 MB"
std::string SizeText(uint64_t bytes) {
    if (bytes < 1024 * 1024) return std::format("{} KB", (bytes + 1023) / 1024);
    if (bytes < 1024ull * 1024 * 1024) return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return BytesText(bytes);
}

std::string Formats(const std::vector<std::string> &formats) {
    std::string out;
    for (const std::string &f : formats) {
        std::string u = f;
        std::transform(u.begin(), u.end(), u.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        out += (out.empty() ? "." : ", .") + u;
    }
    return out;
}

// An icon and a number after it (a card's likes and views): its width.
float Stat(kit::Ui &ui, const char *icon, bool solid, int value, float x, float cy, uint32_t colour) {
    const float size = 24;
    if (solid) ui.IconFill(icon, x, cy - size / 2, size, colour, 0);
    else ui.Icon(icon, x, cy - size / 2, size, colour, 2.0f);
    const std::string text = cards::Thousands(value);
    const float em = ui.theme.type.caption;
    ui.Text(kit::Weight::SemiBold, em, x + size + 8, cy - em * kit::kLine / 2, colour, text);
    return size + 8 + ui.TextWidth(kit::Weight::SemiBold, em, text);
}

// Where a picture is not shown: the surface, and an icon on it.
void NoPicture(kit::Ui &ui, const kit::Rect &r, const char *icon, float radius, ImDrawFlags flags) {
    const auto &pal = ui.theme.pal;
    ui.RectFill(r.x0, r.y0, r.x1, r.y1, Mix(pal.surface_alt, pal.text, 0.05f), radius, 1, flags);
    const float size = std::min(56.0f, r.H() * 0.4f);
    ui.Icon(icon, (r.x0 + r.x1 - size) / 2, (r.y0 + r.y1 - size) / 2, size, pal.text_faint, 2.0f);
}

} // namespace

GetModsView::GetModsView(core::mods::IModSource &source, core::mods::IModManager &mods, IRemotePictures &pictures, IAppControl &app,
                         const core::i18n::ITextCatalog &text)
    : source_(source), mods_(mods), pictures_(pictures), app_(app), text_(text) {}

void GetModsView::Show(int game, const std::string &game_name) {
    game_name_ = game_name;
    if (game == query_.game) return;
    query_ = {};
    query_.game = game;
    asked_ = {};
    search_.clear();
    sort_ = 0;
    open_.reset();
}

bool GetModsView::Back() {
    if (!open_) return false;
    open_.reset();
    return true;
}

void GetModsView::List() {
    asked_ = query_;
    source_.List(query_);
}

Picture GetModsView::Shown(const std::string &url, bool mature) {
    if (url.empty() || (mature && !mature_)) return {};
    return pictures_.Preview(url);
}

// The row on top: the search, then at the right the order, the mature switch, a mod's archive from the disk and the
// site's own page. Its height.
float GetModsView::Bar(kit::Ui &ui, float x0, float y, float x1, bool can_zip, const std::function<void()> &install_zip) {
    const std::vector<std::string> sorts = {Fill(text_, "mods.sort.popular"), Fill(text_, "mods.sort.newest"), Fill(text_, "mods.sort.liked")};
    sort_ = std::clamp(sort_, 0, static_cast<int>(sorts.size()) - 1);
    const kit::ButtonSpec order = toolbar::Small("getmods.sort", "filter", sorts[static_cast<size_t>(sort_)], search_.empty()); // a search is by relevance
    const std::string mature = Fill(text_, "mods.mature");
    const kit::ButtonSpec zip = toolbar::Small("getmods.zip", "plus", Fill(text_, "mods.install_zip"), can_zip);
    const kit::ButtonSpec site = toolbar::Small("getmods.site", "globe", Fill(text_, "mods.explore"));
    const float tools = ui.ButtonWidth(order) + toolbar::SwitchWidth(ui, mature) + ui.ButtonWidth(zip) + ui.ButtonWidth(site) + 4 * toolbar::kGap;

    ui.BeginGroup("getmods.bar");
    kit::TextSpec search;
    search.id = "getmods.search";
    search.label = Fill(text_, "mods.search");
    search.placeholder = Fill(text_, "mods.search.placeholder");
    search.title = Fill(text_, "mods.search.title", {{"game", game_name_}});
    search.max_length = 48;
    float x = std::max(x0 + 260, x1 - tools);
    if (toolbar::SearchField(ui, search, &search_, x0, y, x - toolbar::kGap).changed) {
        search_ = Trimmed(search_);
        query_.search = search_;
        query_.page = 1;
    }
    if (ui.Button(order, x, y).activated && order.enabled) {
        kit::ModalSpec modal;
        modal.id = kOrder;
        modal.title = Fill(text_, "mods.sort");
        for (size_t i = 0; i < sorts.size(); ++i) modal.choices.push_back({sorts[i], "", static_cast<int>(i) == sort_});
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
    }
    x += ui.ButtonWidth(order) + toolbar::kGap;
    x += toolbar::Switch(ui, "getmods.mature", mature, &mature_, x, y).w + toolbar::kGap;
    if (ui.Button(zip, x, y).activated && zip.enabled && install_zip) install_zip();
    x += ui.ButtonWidth(zip) + toolbar::kGap;
    if (ui.Button(site, x, y).activated) app_.OpenUrl(source_.GamePage(query_.game));
    ui.EndGroup();

    if (const auto r = ui.PollModal(kOrder); r.state == kit::ModalResult::Choice && r.index >= 0 && r.index < static_cast<int>(sorts.size()) && r.index != sort_) {
        sort_ = r.index;
        query_.sort = kSorts[sort_];
        query_.page = 1;
    }
    return toolbar::kHeight;
}

float GetModsView::Flow(kit::Ui &ui, float x0, float y0, float x1, bool can_zip, const std::function<void()> &install_zip) {
    const auto &pal = ui.theme.pal;
    if (query_.game <= 0) return 0;
    if (!(asked_ == query_)) List();
    const ModList list = source_.Listing();
    const bool current = list.query == query_; // not an older answer (another game's, another page)
    any_mature_ = std::any_of(list.cards.begin(), list.cards.end(), [](const ModCard &c) { return c.mature; });

    float y = y0;
    y += Bar(ui, x0, y, x1, can_zip, install_zip) + 32;
    ui.BeginGroup("getmods.pane");

    if (!current || list.state == ModList::State::Loading || list.state == ModList::State::Idle) {
        ui.Spinner((x0 + x1) / 2, y + 120);
        y += 260;
    } else if (list.state == ModList::State::Failed) {
        y += ui.Note(Fill(text_, "mods.get.failed"), x0, y, x1, pal.bad) + 20;
        kit::ButtonSpec again;
        again.id = "getmods.again";
        again.icon = "refresh";
        again.label = Fill(text_, "mods.try_again");
        if (ui.Button(again, x0, y).activated) source_.List(query_);
        y += again.height + 20;
    } else if (list.cards.empty()) {
        y += ui.Note(Fill(text_, query_.search.empty() ? "mods.get.none" : "mods.get.none_found", {{"search", query_.search}}), x0, y, x1) + 20;
    } else {
        y += Grid(ui, list, x0, y, x1);
        // the pages: the one shown between the previous and the next
        const int pages = list.Pages();
        if (pages > 1) {
            y += 12;
            kit::ButtonSpec prev;
            prev.id = "getmods.prev";
            prev.icon = "chevronLeft";
            prev.label = Fill(text_, "mods.page.prev");
            prev.min_width = 220;
            prev.enabled = query_.page > 1;
            kit::ButtonSpec next = prev;
            next.id = "getmods.next";
            next.icon = "chevronRight";
            next.label = Fill(text_, "mods.page.next");
            next.enabled = query_.page < pages;
            if (ui.Button(prev, x0, y).activated && prev.enabled) --query_.page;
            if (ui.Button(next, x1 - ui.ButtonWidth(next), y).activated && next.enabled) ++query_.page;
            const std::string at = Fill(text_, "mods.page", {{"page", std::to_string(query_.page)}, {"pages", std::to_string(pages)}});
            const float em = ui.theme.type.body;
            ui.Text(kit::Weight::SemiBold, em, (x0 + x1 - ui.TextWidth(kit::Weight::SemiBold, em, at)) / 2, y + (prev.height - em * kit::kLine) / 2,
                    pal.text_muted, at);
            y += prev.height;
        }
        y += 16;
        y += ui.Note(Fill(text_, "mods.get.caption"), x0, y, x1) + 20;
    }
    ui.EndGroup();
    return y - y0;
}

void GetModsView::Overlays(kit::Ui &ui, const core::mods::GameMods &game, bool busy, std::vector<kit::Hint> &hints) {
    if (query_.game <= 0) return;
    if (open_) Drawer(ui, game, busy, hints);
    if (any_mature_ || (open_ && open_->mature)) {
        hints.push_back({kit::Pad::Y, Fill(text_, mature_ ? "mods.hint.mature.hide" : "mods.hint.mature.show")});
        if (ui.Pressed(kit::Pad::Y)) mature_ = !mature_;
    }
    if (const auto r = ui.PollModal(kConfirm); r.state == kit::ModalResult::Action && r.index == 0 && !busy) Install(game);
}

float GetModsView::Grid(kit::Ui &ui, const ModList &list, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const int cols = x1 - x0 > 1500 ? 4 : 3;
    const float gap = 24, cw = (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols), ih = cw * 9 / 16, ch = ih + 136;
    const float top = y;
    int n = 0;
    for (const ModCard &card : list.cards) {
        const float cx = x0 + static_cast<float>(n % cols) * (cw + gap), cy = top + static_cast<float>(n / cols) * (ch + gap);
        ++n;
        const kit::Rect r{cx, cy, cx + cw, cy + ch};
        const kit::Reply reply = cards::Card(ui, "getmods.card." + std::to_string(card.id), r, pal.surface, WithAlpha(pal.rule, 1), 20);
        if (reply.activated && !open_) {
            open_ = card;
            source_.Open(query_.game, card.id);
        }
        const kit::Rect shot{cx, cy, cx + cw, cy + ih};
        if (const Picture p = Shown(card.thumb, card.mature))
            ui.Image(p.id, p.w, p.h, shot.x0, shot.y0, shot.x1, shot.y1, 20, 1, ImDrawFlags_RoundCornersTop);
        else NoPicture(ui, shot, card.mature && !mature_ ? "eyeOff" : "package", 20, ImDrawFlags_RoundCornersTop);
        if (card.mature) {
            cards::Chip chip;
            chip.text = Fill(text_, "mods.mature");
            chip.fill = WithAlpha(pal.bad, 0.9f);
            chip.fg = cards::OnColour(pal.bad);
            chip.em = 20, chip.height = 36;
            cards::DrawChip(ui, chip, cx + 12, cy + 12);
        }
        const float tx0 = cx + 18, tx1 = cx + cw - 18;
        float ty = cy + ih + 14;
        ui.TextFit(kit::Weight::SemiBold, 27, tx0, ty, pal.text, card.name, tx1 - tx0);
        ty += 27 * kit::kLine + 4;
        ui.TextFit(kit::Weight::Regular, type.caption, tx0, ty, pal.text_muted, Fill(text_, "mods.by", {{"author", card.author}}), tx1 - tx0);
        const float sy = cy + ch - 26;
        float sx = tx0;
        sx += Stat(ui, "fill.star", true, card.likes, sx, sy, pal.text_muted) + 22;
        sx += Stat(ui, "eye", false, card.views, sx, sy, pal.text_muted) + 22;
        if (!card.category.empty() && sx < tx1)
            ui.TextFit(kit::Weight::Regular, type.caption, sx, sy - type.caption * kit::kLine / 2, pal.text_faint, card.category, tx1 - sx);
    }
    const int rows = (n + cols - 1) / cols;
    return static_cast<float>(rows) * (ch + gap);
}

// A mod's page, in a drawer: its pictures, its details, its description, its files.
void GetModsView::Drawer(kit::Ui &ui, const core::mods::GameMods &game, bool busy, std::vector<kit::Hint> &hints) {
    if (ui.LayerDismissed(kDrawer)) {
        open_.reset();
        return;
    }
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const ModCard card = *open_;
    const ModDetail d = source_.Detail(card.id);
    kit::DrawerSpec spec;
    spec.id = kDrawer;
    spec.icon = "package";
    spec.title = card.name;
    spec.subtitle = Fill(text_, "mods.by", {{"author", card.author}});
    spec.width = std::min(1100.0f, ui.W() * 0.62f);
    spec.bottom = ui.H() - ui.theme.m.hint_bar;
    const kit::Rect area = ui.BeginDrawer(spec);
    const float pad = 36, x0 = area.x0 + pad, x1 = area.x1 - pad, top = area.y0 + ui.theme.m.header + 16;
    ui.BeginGroup("getmods.mod.group");
    const float off = ui.BeginScroll("getmods.mod.scroll." + std::to_string(card.id), kit::Rect{x0 - 16, top, x1 + 16, area.y1 - pad});
    float y = top - off;
    if (d.state == ModDetail::State::Failed) {
        const auto known = text_.Find("mods.get.page_failed." + d.error);
        y += ui.Note(known ? std::string(*known) : Fill(text_, "mods.get.page_failed.net"), x0, y, x1, pal.bad) + 20;
        kit::RowSpec again;
        again.id = "getmods.mod.again";
        again.icon = "refresh";
        again.label = Fill(text_, "mods.try_again");
        const kit::Reply r = ui.ActionRow(again, x0 - 12, y, x1 + 12);
        if (r.activated) source_.Open(query_.game, card.id);
        y += r.h;
    } else if (d.state != ModDetail::State::Ready) {
        ui.Spinner((x0 + x1) / 2, y + 140);
        y += 280;
    } else {
        // its pictures, three at most across
        const size_t shots = std::min<size_t>(d.shots.size(), 3);
        if (shots > 0) {
            const float gap = 16, sw = (x1 - x0 - gap * static_cast<float>(shots - 1)) / static_cast<float>(shots),
                        sh = std::min(sw * 9 / 16, 300.0f);
            for (size_t i = 0; i < shots; ++i) {
                const float sx = x0 + static_cast<float>(i) * (sw + gap);
                if (const Picture p = Shown(d.shots[i], d.mature)) ui.Image(p.id, p.w, p.h, sx, y, sx + sw, y + sh, 16);
                else NoPicture(ui, kit::Rect{sx, y, sx + sw, y + sh}, d.mature && !mature_ ? "eyeOff" : "package", 16, 0);
            }
            y += sh + 20;
        }
        if (d.mature) y += ui.Note(Fill(text_, "mods.mature.note"), x0, y, x1, pal.warn) + 16;
        // its details, as chips that wrap
        std::vector<std::string> chips;
        if (!d.version.empty()) chips.push_back(Fill(text_, "mods.version", {{"version", d.version}}));
        if (!d.category.empty()) chips.push_back(d.category);
        chips.push_back(Fill(text_, "mods.likes", {{"count", cards::Thousands(d.likes)}}));
        chips.push_back(Fill(text_, "mods.downloads", {{"count", cards::Thousands(d.downloads)}}));
        if (!d.license.empty() && d.license != "-") chips.push_back(Fill(text_, "mods.license", {{"license", d.license}}));
        float cx = x0;
        for (const std::string &text : chips) {
            cards::Chip chip;
            chip.text = text;
            chip.fill = Mix(pal.surface_alt, pal.text, 0.06f);
            chip.fg = pal.text;
            const float w = cards::ChipWidth(ui, chip);
            if (cx > x0 && cx + w > x1) cx = x0, y += chip.height + 10;
            cx += cards::DrawChip(ui, chip, cx, y) + 10;
        }
        y += 44 + 24;
        if (!d.text.empty()) y += ui.TextWrap(kit::Weight::Regular, type.body, x0, y, pal.text, d.text, x1 - x0, type.body_line) + 24;
        y += ui.Section(Fill(text_, "mods.files"), x0, y, x1, 10) + 8;
        y += Files(ui, d, game, busy, x0, y, x1);
    }
    kit::RowSpec site;
    site.id = "getmods.mod.site";
    site.icon = "globe";
    site.label = Fill(text_, "mods.open_site");
    site.kind = kit::RowKind::Chevron;
    y += 12;
    const kit::Reply r = ui.ActionRow(site, x0 - 12, y, x1 + 12);
    if (r.activated && !card.url.empty()) app_.OpenUrl(card.url);
    y += r.h;
    ui.EndScroll(y + off - top + 20);
    ui.EndGroup();
    ui.EndDrawer();
    hints.push_back({kit::Pad::Accept, Fill(text_, "hint.select")});
}

float GetModsView::Files(kit::Ui &ui, const ModDetail &d, const core::mods::GameMods &game, bool busy, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    if (d.files.empty()) return ui.Note(Fill(text_, "mods.files.none"), x0, y, x1) + 16;
    const std::vector<std::string> formats = game.installer->Formats();
    for (const ModFile &f : d.files) {
        kit::RowSpec row;
        row.id = "getmods.file." + std::to_string(f.id);
        row.icon = "download";
        row.label = f.name;
        row.kind = kit::RowKind::Chevron;
        row.subtitle = SizeText(f.size) + " · " + Fill(text_, "mods.downloads", {{"count", cards::Thousands(f.downloads)}});
        const bool format = core::mods::HasFormat(f.name, formats);
        if (!f.clean) row.captions.push_back({Fill(text_, "mods.file.unscanned"), pal.warn});
        else if (!format) row.captions.push_back({Fill(text_, "mods.file.format", {{"formats", Formats(formats)}}), pal.warn});
        else if (!f.description.empty()) row.captions.push_back({f.description, 0});
        row.enabled = f.clean && format && !busy;
        const kit::Reply r = ui.ActionRow(row, x0 - 12, y, x1 + 12);
        if (r.activated && row.enabled) {
            asked_mod_ = d;
            asked_file_ = f;
            kit::ModalSpec modal;
            modal.id = kConfirm;
            modal.title = Fill(text_, "mods.get.confirm.title", {{"name", d.name}});
            modal.body = Fill(text_, "mods.get.confirm.body", {{"file", f.name}, {"size", SizeText(f.size)}, {"game", game_name_}});
            modal.paras.push_back({Fill(text_, "mods.get.confirm.unchecked"), kit::ModalPara::Plain});
            modal.paras.push_back({Fill(text_, "mods.get.confirm.note"), kit::ModalPara::Muted});
            kit::ModalAction yes;
            yes.label = Fill(text_, "mods.get.confirm");
            yes.kind = kit::ButtonKind::Primary;
            modal.actions = {yes};
            modal.bottom = Fill(text_, "common.cancel");
            ui.OpenModal(modal);
        }
        y += r.h + 8;
    }
    return y - top;
}

void GetModsView::Install(const core::mods::GameMods &game) {
    if (asked_file_.url.empty()) return;
    core::mods::ModJobRequest request;
    request.label = asked_mod_.name;
    request.archive = mods_.DownloadPath(asked_file_.name);
    core::mods::RemoteArchive remote;
    remote.url = asked_file_.url;
    remote.size = asked_file_.size;
    remote.md5 = asked_file_.md5;
    request.download = remote;
    request.options.name = asked_mod_.name;
    core::mods::ModOrigin origin;
    origin.id = asked_mod_.id;
    origin.name = asked_mod_.name;
    origin.author = asked_mod_.author;
    origin.version = asked_mod_.version;
    origin.category = asked_mod_.category;
    origin.license = asked_mod_.license;
    origin.url = asked_mod_.url;
    origin.text = asked_mod_.text;
    origin.file_id = asked_file_.id;
    origin.file_name = asked_file_.name;
    origin.file_size = asked_file_.size;
    origin.likes = asked_mod_.likes;
    origin.downloads = asked_mod_.downloads;
    origin.views = asked_mod_.views;
    origin.thumb_url = open_ && open_->id == asked_mod_.id ? open_->thumb : std::string();
    request.origin = origin;
    request.installer = game.installer;
    request.store = game.store;
    mods_.Install(std::move(request));
}

} // namespace infinity::ui
