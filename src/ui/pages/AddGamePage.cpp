#include "ui/pages/AddGamePage.h"

#include <algorithm>

#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

enum How { kInstall = 0, kFound = 1, kFolder = 2 };

const core::games::FoundInstall *FoundFor(const core::games::IGameService &games, std::string_view id) {
    for (const auto &f : games.Found())
        if (f.game->Id() == id) return &f;
    return nullptr;
}

} // namespace

AddGamePage::AddGamePage(INavigator &navigator, IAppControl &app, core::games::IGameService &games, IGameArt &art,
                         GameSelection &selection, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), app_(app), games_(games), art_(art), selection_(selection), text_(text) {}

void AddGamePage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("plus", Fill(text_, "add.title"));
    const float x0 = 160, x1 = ui.W() - 160, top = m.header, bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("addgame.list", kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top + 30 - off;
    bool first = true;
    for (const core::games::GameDescriptor &game : games_.Catalog().All()) {
        const bool listed = games_.Find(game.Id()) != nullptr;
        kit::RowSpec row;
        row.id = "addgame." + game.Id();
        row.label = game.Name();
        row.kind = kit::RowKind::Chevron;
        row.enabled = !listed;
        row.is_default = first && !listed;
        if (listed) row.subtitle = Fill(text_, "add.on_home");
        else if (FoundFor(games_, game.Id())) row.subtitle = Fill(text_, "add.found");
        if (const Picture pic = art_.Get(game.Id(), ArtKind::Square)) row.art.image = pic.id;
        else row.icon = "play";
        const kit::Reply r = ui.ActionRow(row, x0, y, x1);
        if (r.activated && !listed) AskHow(ui, game);
        y += r.h + 8;
        if (!listed) first = false;
    }
    ui.EndScroll(y + off - top);
    Answer(ui);
    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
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
