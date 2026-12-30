#include "ui/pages/AddGamePage.h"

#include <algorithm>
#include <utility>

#include "core/games/SettingText.h"
#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/ExtrasView.h"
#include "ui/pages/ModPicker.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using core::games::ShelfItem;
using core::games::ShelfState;

namespace {

enum How { kInstall = 0, kFound = 1, kFolder = 2, kLeft = 3 };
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

} // namespace

AddGamePage::AddGamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, const core::games::IGameCatalog &soon,
                         const core::games::INewGames &new_games, IGameArt &art, const core::i18n::IGameTexts &game_texts, GameSelection &selection,
                         const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), games_(games), soon_(soon), new_games_(new_games), art_(art), game_texts_(game_texts), selection_(selection),
      text_(text), uninstall_(games, text) {}

void AddGamePage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("plus", Fill(text_, "add.title"));
    const float x0 = 160, x1 = ui.W() - 160, bottom = ui.H() - m.hint_bar;
    float y = m.header + 16;
    y += Search(ui, x0, y, x1) + 20;

    // what the field holds, or what the keyboard over it holds now: the cards follow the typing
    std::string filter = search_;
    if (const kit::KeyboardResult live = ui.PollKeyboard(kSearch); live.state == kit::KeyboardResult::Open) filter = live.text;
    std::vector<ShelfItem> items = core::games::ArrangeShelf(games_.Catalog(), games_.Games(), games_.Found(), filter);
    std::stable_partition(items.begin(), items.end(), [this](const ShelfItem &item) { return IsNew(item); });
    std::vector<const core::games::GameDescriptor *> soon;
    for (const core::games::GameDescriptor &game : soon_.All())
        if (core::games::NameMatches(game.Name(), Trimmed(filter))) soon.push_back(&game);
    const float top = !items.empty() && IsNew(items.front()) ? 44 : 16; // the first row's light has its room
    if (!selection_.add_game.empty()) {
        ui.SetFocus("addgame.card." + selection_.add_game);
        const core::games::GameDescriptor *game = games_.Catalog().Find(std::exchange(selection_.add_game, {}));
        if (std::exchange(selection_.add_now, false) && game) AskHow(ui, *game);
    }

    const float off = ui.BeginScroll("addgame.grid", kit::Rect{x0 - 40, y, x1 + 40, bottom});
    const float gy = y + top - off;
    float h = 0;
    if (items.empty() && soon.empty()) h = ui.Note(Trimmed(filter).empty() ? Fill(text_, "home.games.none") : Fill(text_, "add.none_found", {{"search", Trimmed(filter)}}), x0, gy, x1);
    else h = Grid(ui, items, soon, x0, gy, x1);
    ui.EndScroll(h + top + 32);

    std::vector<kit::Hint> hints;
    if (uninstall_.Frame(ui, hints)) {
        games_.Refresh();
        if (games_.Switched({})) app_.RequestReload(kId); // another recomp of it is there
    }
    Answer(ui);
    if (!uninstall_.IsOpen()) {
        hints = {{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}, {kit::Pad::Y, Fill(text_, "add.own")}};
        if (ui.Pressed(kit::Pad::Y) && !ui.AnyModal() && !ui.KeyboardOpen()) selection_.own_game.clear(), navigator_.Push("owngame");
    }
    ui.HintBar(hints);
}

bool AddGamePage::IsNew(const ShelfItem &item) const { return !item.listed && new_games_.IsNew(item.game->Id()) && games_.BuiltHere(item.game->Id()); }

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

float AddGamePage::Grid(kit::Ui &ui, const std::vector<ShelfItem> &items, const std::vector<const core::games::GameDescriptor *> &soon, float x0, float y,
                        float x1) {
    const auto &pal = ui.theme.pal;
    // portrait cards about 230 across, three to six in a row
    const float gap = 32;
    const int cols = std::clamp(static_cast<int>((x1 - x0 + gap) / (230 + gap)), 3, 6);
    const float cw = (x1 - x0 - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    const float ch = cards::CoverHeight(cw);
    const auto place = [&](int i) { return ImVec2(x0 + static_cast<float>(i % cols) * (cw + gap), y + static_cast<float>(i / cols) * (ch + gap)); };
    for (int i = 0; i < static_cast<int>(items.size()) && IsNew(items[static_cast<size_t>(i)]); ++i) { // the new ones come first
        const ImVec2 at = place(i);
        cards::NewGlow(ui, kit::Rect{at.x, at.y, at.x + cw, at.y + ch}, items[static_cast<size_t>(i)].game->infinity.accent);
    }
    int n = 0;
    // a card's name, art and marks
    const auto card = [&](const core::games::GameDescriptor &game) {
        cards::Cover cover;
        cover.id = "addgame.card." + game.Id();
        cover.name = game.Name();
        cover.flags = n == 0 ? kit::kStopDefault : 0u;
        ++n;
        // the box art (the Home tile's square art cropped to it when there is none)
        Picture pic = art_.Get(game.Id(), ArtKind::Cover);
        if (!pic) pic = art_.Get(game.Id(), ArtKind::Square);
        if (pic) cover.image = pic.id, cover.image_w = pic.w, cover.image_h = pic.h;
        if (game.infinity.stage == core::games::GameStage::Beta) cover.badge = Fill(text_, "game.stage.beta");
        if (const std::string tip = CrossPlayTip(text_, games_.Extras(game.Id()).get()); !tip.empty()) cover.mark = Fill(text_, "game.crossplay"), cover.mark_tip = tip, cover.mark_told = true;
        return cover;
    };
    for (const ShelfItem &item : items) {
        const core::games::GameDescriptor &game = *item.game;
        const auto [cx, cy] = place(n);
        cards::Cover cover = card(game);
        const bool unbuilt = item.state == ShelfState::NotInstalled && !item.listed && !games_.BuiltHere(game.Id());
        if (unbuilt) cover.faded = true, cover.badge = Fill(text_, "add.no_linux");
        else if (IsNew(item)) cover.fresh = Fill(text_, "add.new");
        switch (item.state) {
        case ShelfState::FromRecompLauncher: cover.state = Fill(text_, "add.state.found"), cover.dot = pal.accent; break;
        case ShelfState::NotInstalled: cover.state = Fill(text_, "add.state.not_installed"); break;
        case ShelfState::Installed:
            cover.state = Fill(text_, item.listed && item.listed->facts.installed ? "add.state.installed" : "add.on_home");
            cover.dot = pal.good;
            break;
        }
        if (cards::DrawCover(ui, cover, cx, cy, cw).activated && !uninstall_.IsOpen()) Pick(ui, item);
    }
    for (const core::games::GameDescriptor *game : soon) {
        const auto [cx, cy] = place(n);
        cards::Cover cover = card(*game);
        cover.faded = true;
        cover.badge = Fill(text_, "game.stage.soon");
        cover.state = Fill(text_, "add.state.soon");
        if (cards::DrawCover(ui, cover, cx, cy, cw).activated && !uninstall_.IsOpen()) TellSoon(ui, *game);
    }
    const int rows = (n + cols - 1) / cols;
    return static_cast<float>(rows) * (ch + gap) - gap;
}

// A game coming soon: what it is, and that it cannot be added yet.
void AddGamePage::TellSoon(kit::Ui &ui, const core::games::GameDescriptor &game) {
    std::string about = game.infinity.about;
    if (const auto own = game_texts_.For(game.Id()))
        if (const auto translated = own->Find(core::games::setting_keys::kAbout)) about = std::string(*translated);
    kit::ModalSpec modal;
    modal.id = "addgame.soon";
    modal.title = Fill(text_, "add.soon.title", {{"game", game.Name()}});
    modal.body = (about.empty() ? "" : about + "\n\n") + Fill(text_, "add.soon.body");
    modal.bottom = Fill(text_, "hint.close");
    ui.OpenModal(modal);
}

void AddGamePage::Pick(kit::Ui &ui, const ShelfItem &item) {
    if (games_.Switched(item.game->Id())) ShowError(ui, "other", WhyBusy()); // it comes back as another install once nothing runs
    else if (!item.listed && games_.ModsOf(item.game->Id()).size() > 1) AskMod(ui, *item.game);
    else if (!item.listed) AskHow(ui, *item.game);                                       // add it
    else if (item.state == ShelfState::FromRecompLauncher) AskSetUp(ui, *item.game); // set it up, or uninstall it
    else uninstall_.Open(item.game->Id());                                            // installed: uninstall it
}

std::string AddGamePage::WhyBusy() const {
    return Fill(text_, games_.Playing().phase == core::games::PlaySnapshot::Phase::Running ? "launcher.settings.library.why.playing" : "setup.error.busy");
}

void AddGamePage::AskMod(kit::Ui &ui, const core::games::GameDescriptor &game) {
    asking_ = game.Id();
    ui.OpenModal(ModPicker(text_, "addgame.mod", game.Name(), Fill(text_, "add.mod.body"), games_.ModsOf(game.Id())));
}

void AddGamePage::AskHow(kit::Ui &ui, const core::games::GameDescriptor &game) {
    asking_ = game.Id();
    how_.clear();
    kit::ModalSpec modal;
    modal.id = "addgame.how";
    modal.title = Fill(text_, "add.how.title", {{"game", game.Name()}});
    const auto plan = games_.PlanFresh(game.Id());
    const auto *found = FoundFor(games_, game.Id());
    modal.body = Fill(text_, plan.blocker == "no-linux" && !found ? "setup.error.no-linux" : "add.how.body");
    if (found) {
        modal.choices.push_back({Fill(text_, "add.how.found"),
                                 Fill(text_, "add.how.found.caption", {{"path", core::platform::ToUtf8(found->facts.install)}}), false});
        how_.push_back(kFound);
    }
    if (plan.blocker != "no-package" && plan.blocker != "no-linux") {
        const std::string path = core::platform::ToUtf8(games_.NewInstallDir(game.Id()));
        const bool plain = !game.manifest.prepare || !game.infinity.disk_bytes; // it takes no copy, or does not say how much it needs
        modal.choices.push_back({Fill(text_, "add.how.install"),
                                 Fill(text_, plain ? "add.how.install.plain" : "add.how.install.caption", {{"path", path}, {"size", BytesText(game.infinity.disk_bytes)}}),
                                 false});
        how_.push_back(kInstall);
    }
    if (games_.LeftBehind(game.Id())) { // taken off Home with its files left, or a setup that never ended
        modal.choices.push_back({Fill(text_, "add.how.left"),
                                 Fill(text_, "add.how.left.caption", {{"path", core::platform::ToUtf8(games_.NewInstallDir(game.Id()))}}), false});
        how_.push_back(kLeft);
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
    if (const kit::ModalResult mod = ui.PollModal("addgame.mod"); mod.state == kit::ModalResult::Choice && mod.index >= 0) {
        const std::vector<core::games::ModOption> &mods = games_.ModsOf(asking_);
        const auto *game = games_.Catalog().Find(asking_);
        const auto *chosen = static_cast<size_t>(mod.index) < mods.size() ? &mods[static_cast<size_t>(mod.index)] : nullptr;
        if (game && chosen && chosen->in_use) AskHow(ui, *game);
        else if (chosen) UseApp(ui, chosen->app);
    }
    if (const kit::ModalResult community = ui.PollModal("addgame.community"); community.state == kit::ModalResult::Action && community_) {
        const core::games::CommunityApp agreed = *std::exchange(community_, std::nullopt);
        if (games_.AgreeToCommunity(agreed)) UseApp(ui, agreed.app);
        else ShowError(ui, "other", Fill(text_, "setup.error.disk"));
    }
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
        case kLeft: uninstall_.Open(asking_); break;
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

void AddGamePage::UseApp(kit::Ui &ui, const std::string &app) {
    std::string error;
    if (!app_.CanReload()) ShowError(ui, "other", WhyBusy());
    else if (games_.UseApp(asking_, app, &error)) selection_.add_game = asking_, selection_.add_now = true, app_.RequestReload(kId); // here again, with that one
    else if (error == "community" && (community_ = games_.AskCommunity(asking_, app))) ui.OpenModal(CommunityModal(text_, "addgame.community", *community_));
    else ShowError(ui, "other", error);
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
