#include "ui/pages/AddGamePage.h"

#include <algorithm>

#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using core::games::ShelfItem;
using core::games::ShelfState;
using cards::Mix;

namespace {

enum How { kInstall = 0, kFound = 1, kFolder = 2 };
constexpr const char *kSearch = "addgame.search";

const core::games::FoundInstall *FoundFor(const core::games::IGameService &games, std::string_view id) {
    for (const auto &f : games.Found())
        if (f.game->Id() == id) return &f;
    return nullptr;
}

std::string Trimmed(const std::string &s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// A card's state: a pill with a dot of its colour and its word, at most max wide (the word cut with "…").
void StateChip(kit::Ui &ui, const std::string &text, uint32_t dot, float x, float y, float max) {
    const auto &pal = ui.theme.pal;
    const float em = 20, h = 36, inner = h * 0.375f + 18;
    const float w = std::min(max, ui.TextWidth(kit::Weight::SemiBold, em, text) + inner + h * 0.375f);
    ui.RectFill(x, y, x + w, y + h, Mix(pal.surface_alt, pal.text, 0.06f), h / 2);
    ui.Disc(x + h * 0.375f + 5, y + h / 2, 5, dot);
    ui.TextFit(kit::Weight::SemiBold, em, x + inner, y + (h - em * kit::kLine) / 2, pal.text_muted, text, w - inner - h * 0.3f);
}

} // namespace

AddGamePage::AddGamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art,
                         GameSelection &selection, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), games_(games), art_(art), selection_(selection), text_(text), uninstall_(games, text) {}

void AddGamePage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("plus", Fill(text_, "add.title"));
    const float x0 = 160, x1 = ui.W() - 160, bottom = ui.H() - m.hint_bar;
    float y = m.header + 16;
    y += Search(ui, x0, y, x1) + 20;

    // what the field holds, or what the keyboard over it holds now: the cards follow the typing
    std::string filter = search_;
    if (const kit::KeyboardResult live = ui.PollKeyboard(kSearch); live.state == kit::KeyboardResult::Open) filter = live.text;
    const std::vector<ShelfItem> items = core::games::ArrangeShelf(games_.Catalog(), games_.Games(), games_.Found(), filter);

    const float off = ui.BeginScroll("addgame.grid", kit::Rect{x0 - 40, y, x1 + 40, bottom});
    const float gy = y + 16 - off;
    float h = 0;
    if (items.empty()) h = ui.Note(Fill(text_, "add.none_found", {{"search", Trimmed(filter)}}), x0, gy, x1);
    else h = Grid(ui, items, x0, gy, x1);
    ui.EndScroll(h + 16 + 32);

    std::vector<kit::Hint> hints;
    if (uninstall_.Frame(ui, hints)) games_.Refresh();
    Answer(ui);
    if (!uninstall_.IsOpen()) hints = {{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}};
    ui.HintBar(hints);
}

float AddGamePage::Search(kit::Ui &ui, float x0, float y, float x1) {
    kit::TextSpec search;
    search.id = kSearch;
    search.label = Fill(text_, "add.search");
    search.placeholder = Fill(text_, "add.search.placeholder");
    search.title = Fill(text_, "add.search.title");
    search.max_length = 40;
    search.field_width = 760;
    const kit::Reply r = ui.TextRow(search, &search_, x0 - 12, y, x1 + 12);
    if (r.changed) search_ = Trimmed(search_);
    return r.h;
}

float AddGamePage::Grid(kit::Ui &ui, const std::vector<ShelfItem> &items, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    // portrait cards about 230 across, three to six in a row
    const float gap = 32;
    const int cols = std::clamp(static_cast<int>((x1 - x0 + gap) / (230 + gap)), 3, 6);
    const float cw = (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols), ih = cw * 1.5f;
    const float name_em = 26, chip_h = 36, ch = ih + 16 + name_em * kit::kLine + 10 + chip_h + 18;
    const float radius = 20;
    int n = 0;
    for (const ShelfItem &item : items) {
        const core::games::GameDescriptor &game = *item.game;
        const float cx = x0 + static_cast<float>(n % cols) * (cw + gap), cy = y + static_cast<float>(n / cols) * (ch + gap);
        const kit::Rect r{cx, cy, cx + cw, cy + ch};
        const kit::Reply reply =
            cards::Card(ui, "addgame.card." + game.Id(), r, pal.surface, cards::WithAlpha(pal.rule, 1), radius, n == 0 ? kit::kStopDefault : 0u);
        ++n;

        // the box art (the Home tile's square art cropped to it when there is none)
        Picture pic = art_.Get(game.Id(), ArtKind::Cover);
        if (!pic) pic = art_.Get(game.Id(), ArtKind::Square);
        if (pic) {
            ui.Image(pic.id, pic.w, pic.h, cx, cy, cx + cw, cy + ih, radius, 1, ImDrawFlags_RoundCornersTop);
        } else {
            ui.RectFill(cx, cy, cx + cw, cy + ih, Mix(pal.surface_alt, pal.text, 0.05f), radius, 1, ImDrawFlags_RoundCornersTop);
            ui.Icon("play", cx + (cw - 56) / 2, cy + (ih - 56) / 2, 56, pal.text_faint, 2.0f);
        }

        const float tx0 = cx + 16, tx1 = cx + cw - 16;
        float ty = cy + ih + 16;
        ui.TextFit(kit::Weight::SemiBold, name_em, tx0, ty, pal.text, game.Name(), tx1 - tx0);
        ty += name_em * kit::kLine + 10;
        std::string state;
        uint32_t dot = pal.text_faint;
        switch (item.state) {
        case ShelfState::FromRecompLauncher: state = Fill(text_, "add.state.found"), dot = pal.accent; break;
        case ShelfState::NotInstalled: state = Fill(text_, "add.state.not_installed"); break;
        case ShelfState::Installed:
            state = Fill(text_, item.listed && item.listed->facts.installed ? "add.state.installed" : "add.on_home");
            dot = pal.good;
            break;
        }
        StateChip(ui, state, dot, tx0, ty, tx1 - tx0);

        if (reply.activated && !uninstall_.IsOpen()) Pick(ui, item);
    }
    const int rows = (n + cols - 1) / cols;
    return static_cast<float>(rows) * (ch + gap) - gap;
}

void AddGamePage::Pick(kit::Ui &ui, const ShelfItem &item) {
    if (!item.listed) AskHow(ui, *item.game);                                       // add it
    else if (item.state == ShelfState::FromRecompLauncher) AskSetUp(ui, *item.game); // set it up, or uninstall it
    else uninstall_.Open(item.game->Id());                                            // installed: uninstall it
}

void AddGamePage::AskHow(kit::Ui &ui, const core::games::GameDescriptor &game) {
    asking_ = game.Id();
    how_.clear();
    kit::ModalSpec modal;
    modal.id = "addgame.how";
    modal.title = Fill(text_, "add.how.title", {{"game", game.Name()}});
    modal.body = Fill(text_, "add.how.body");
    if (const auto *found = FoundFor(games_, game.Id())) {
        modal.choices.push_back({Fill(text_, "add.how.found"),
                                 Fill(text_, "add.how.found.caption", {{"path", core::platform::ToUtf8(found->facts.install)}}), false});
        how_.push_back(kFound);
    }
    const auto plan = games_.PlanFresh(game.Id());
    if (plan.blocker != "no-package") {
        const std::string path = core::platform::ToUtf8(core::games::GameLibrary::DefaultInstallDir(game.Id()));
        modal.choices.push_back({Fill(text_, "add.how.install"),
                                 Fill(text_, "add.how.install.caption", {{"path", path}, {"size", BytesText(game.infinity.disk_bytes)}}),
                                 false});
        how_.push_back(kInstall);
    }
    modal.choices.push_back({Fill(text_, "add.how.folder"), Fill(text_, "add.how.folder.caption"), false});
    how_.push_back(kFolder);
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
}

// A Recomp Launcher install on Home that Infinity has not set up: its page, where that is done, or uninstalling it.
void AddGamePage::AskSetUp(kit::Ui &ui, const core::games::GameDescriptor &game) {
    asking_ = game.Id();
    kit::ModalSpec modal;
    modal.id = "addgame.setup";
    modal.title = game.Name();
    modal.body = Fill(text_, "add.setup.body");
    modal.choices.push_back({Fill(text_, "add.setup.open"), Fill(text_, "add.setup.open.caption"), false});
    modal.choices.push_back({Fill(text_, "add.setup.uninstall"), Fill(text_, "add.setup.uninstall.caption"), false});
    modal.bottom = Fill(text_, "common.cancel");
    ui.OpenModal(modal);
}

void AddGamePage::Answer(kit::Ui &ui) {
    const kit::ModalResult how = ui.PollModal("addgame.how");
    if (how.state == kit::ModalResult::Choice && how.index >= 0 && static_cast<size_t>(how.index) < how_.size()) {
        std::string error;
        switch (how_[static_cast<size_t>(how.index)]) {
        case kInstall:
            if (games_.AddNew(asking_, {}, &error)) Opened(asking_);
            else ShowError(ui, "other", error);
            break;
        case kFound:
            if (const auto *found = FoundFor(games_, asking_); found && games_.AddFound(*found, &error)) Opened(asking_);
            else ShowError(ui, "other", error);
            break;
        case kFolder: {
            const auto *game = games_.Catalog().Find(asking_);
            app_.PickFolder("addgame.folder", Fill(text_, "add.pick_folder", {{"game", game ? game->Name() : asking_}}));
            break;
        }
        }
    }
    if (const kit::ModalResult setup = ui.PollModal("addgame.setup"); setup.state == kit::ModalResult::Choice) {
        if (setup.index == 0) Opened(asking_);
        else if (setup.index == 1) uninstall_.Open(asking_);
    }
    if (const auto picked = app_.TakePicked("addgame.folder"); picked && !picked->empty()) {
        std::string game_id, error;
        if (games_.AddFolder(core::platform::FromUtf8(*picked), &game_id, &error)) Opened(game_id);
        else ShowError(ui, error == "not-a-game" ? error : "other", error);
    }
    ui.PollModal("addgame.error");
}

void AddGamePage::Opened(const std::string &game_id) {
    selection_.game_id = game_id;
    navigator_.Pop();
    navigator_.Push("game");
}

void AddGamePage::ShowError(kit::Ui &ui, const std::string &code, const std::string &detail) {
    kit::ModalSpec modal;
    modal.id = "addgame.error";
    modal.title = Fill(text_, "add.error.title");
    modal.body = Fill(text_, "add.error." + code, {{"detail", detail}});
    modal.bottom = Fill(text_, "hint.back");
    ui.OpenModal(modal);
}

} // namespace infinity::ui
