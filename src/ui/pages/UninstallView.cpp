#include "ui/pages/UninstallView.h"

#include <algorithm>

#include "core/platform/Paths.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

constexpr const char *kLayer = "addgame.uninstall";
constexpr const char *kError = "addgame.uninstall.error";

} // namespace

UninstallView::UninstallView(core::games::IGameService &games, const core::i18n::ITextCatalog &text) : games_(games), text_(text) {}

void UninstallView::Open(const std::string &game_id) {
    const core::games::LibraryGame *g = games_.Find(game_id);
    if (!g || !g->facts.game) return;
    game_id_ = game_id;
    game_name_ = g->facts.game->Name();
    preview_ = games_.PreviewUninstall(game_id);
    choices_ = {};
    height_ = 760;
}

void UninstallView::Close() {
    game_id_.clear();
    preview_ = {};
    choices_ = {};
}

bool UninstallView::Back() {
    if (!IsOpen()) return false;
    Close();
    return true;
}

bool UninstallView::Frame(kit::Ui &ui, std::vector<kit::Hint> &hints) {
    ui.PollModal(kError);
    if (!IsOpen()) return false;
    if (ui.LayerDismissed(kLayer)) {
        Close();
        return false;
    }
    const auto &m = ui.theme.m;
    kit::DrawerSpec spec;
    spec.id = kLayer;
    spec.icon = "trash";
    spec.title = Fill(text_, "add.uninstall.title", {{"game", game_name_}});
    spec.width = std::min(1100.0f, ui.W() - 2 * m.margin);
    spec.bottom = ui.H() - m.hint_bar;
    const float pad = 40;
    spec.height = m.header + 24 + height_ + pad;
    const kit::Rect area = ui.BeginDrawer(spec);
    const float x0 = area.x0 + 52, x1 = area.x1 - 52, top = area.y0 + m.header + 24;
    ui.BeginGroup("addgame.uninstall.group");
    const float off = ui.BeginScroll("addgame.uninstall.scroll", kit::Rect{x0 - 24, top, x1 + 24, area.y1 - pad});
    uninstall_ = false;
    const float h = Content(ui, preview_, x0, top - off, x1);
    ui.EndScroll(h);
    ui.EndGroup();
    ui.EndDrawer();
    height_ = h;
    hints.push_back({kit::Pad::Back, Fill(text_, "common.cancel")});
    hints.push_back({kit::Pad::Accept, Fill(text_, "hint.select")});

    if (uninstall_) {
        std::string error;
        const std::string id = game_id_, name = game_name_;
        const core::games::UninstallChoices choices = choices_;
        Close();
        if (games_.Uninstall(id, choices, &error)) return true;
        game_name_ = name;
        ShowError(ui, error, error);
    }
    return false;
}

float UninstallView::Content(kit::Ui &ui, const core::games::UninstallPreview &p, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    // whose the folder is: "" Infinity's own, which goes; the others' stay unless chosen
    using Origin = core::games::LibraryEntry::Origin;
    const std::string owner = p.owner == Origin::Infinity ? "" : p.owner == Origin::RecompLauncher ? "recomplauncher" : "picked";
    const bool keeps_folder = !owner.empty() && !choices_.foreign_install;
    const std::string install = core::platform::ToUtf8(p.install);
    y += ui.Note(Fill(text_, keeps_folder ? "add.uninstall.body." + owner : "add.uninstall.body", {{"path", install}}), x0, y, x1) + 12;
    const bool blocked = !p.blocker.empty();
    if (blocked) y += ui.Note(Fill(text_, "add.uninstall.blocked." + p.blocker), x0, y, x1, pal.warn) + 12;
    y += 8;

    // the file the setup was given
    kit::RowSpec copy;
    copy.id = "addgame.uninstall.copy";
    copy.icon = "file";
    copy.label = Fill(text_, "add.uninstall.copy");
    copy.enabled = !blocked && p.copy_blocker.empty();
    if (!p.copy_blocker.empty()) copy.captions.push_back({Fill(text_, "add.uninstall.copy." + p.copy_blocker)});
    if (!p.copy.empty()) copy.captions.push_back({core::platform::ToUtf8(p.copy)});
    if (p.copy_on_network && copy.enabled) copy.captions.push_back({Fill(text_, "add.uninstall.copy.network"), pal.warn});
    bool on = copy.enabled && choices_.copy;
    kit::Reply r = ui.ToggleRow(copy, &on, x0 - 12, y, x1 + 12);
    if (r.changed && copy.enabled) choices_.copy = on;
    y += r.h + 8;

    // the saves
    kit::RowSpec saves;
    saves.id = "addgame.uninstall.saves";
    saves.icon = "star";
    saves.label = Fill(text_, "add.uninstall.saves");
    saves.enabled = !blocked && p.saves_blocker.empty();
    if (!p.saves_blocker.empty()) {
        saves.captions.push_back({Fill(text_, "add.uninstall.saves." + p.saves_blocker)});
    } else {
        for (const auto &save : p.saves) saves.captions.push_back({core::platform::ToUtf8(save)}); // every one: what is ticked is what goes
        if (!choices_.saves) saves.captions.push_back({Fill(text_, "add.uninstall.saves.kept")});
    }
    on = saves.enabled && choices_.saves;
    r = ui.ToggleRow(saves, &on, x0 - 12, y, x1 + 12);
    if (r.changed && saves.enabled) choices_.saves = on;
    y += r.h + 8;

    // an install that is not Infinity's, used where it is
    if (!owner.empty()) {
        kit::RowSpec folder;
        folder.id = "addgame.uninstall.folder";
        folder.icon = "folder";
        folder.label = Fill(text_, "add.uninstall." + owner);
        folder.enabled = !blocked;
        folder.captions.push_back({Fill(text_, "add.uninstall." + owner + ".caption"), pal.warn});
        on = folder.enabled && choices_.foreign_install;
        r = ui.ToggleRow(folder, &on, x0 - 12, y, x1 + 12);
        if (r.changed && folder.enabled) choices_.foreign_install = on;
        y += r.h + 8;
    }

    // Cancel and Uninstall, at the right
    y += 24;
    kit::ButtonSpec go;
    go.id = "addgame.uninstall.go";
    go.icon = "trash";
    go.label = Fill(text_, "add.uninstall.confirm");
    go.kind = kit::ButtonKind::Danger;
    go.enabled = !blocked;
    kit::ButtonSpec cancel;
    cancel.id = "addgame.uninstall.cancel";
    cancel.label = Fill(text_, "common.cancel");
    const float gx = x1 - ui.ButtonWidth(go), cx = gx - 20 - ui.ButtonWidth(cancel);
    const bool cancelled = ui.Button(cancel, cx, y).activated;
    if (ui.Button(go, gx, y).activated && go.enabled) uninstall_ = true;
    y += go.height;
    if (cancelled) Close();
    return y - top;
}

void UninstallView::ShowError(kit::Ui &ui, const std::string &code, const std::string &detail) {
    kit::ModalSpec modal;
    modal.id = kError;
    modal.title = Fill(text_, "add.uninstall.error.title", {{"game", game_name_}});
    const bool blocked = code == "playing" || code == "setting-up";
    modal.body = blocked ? Fill(text_, "add.uninstall.blocked." + code) : Fill(text_, "add.uninstall.error.files", {{"detail", detail}});
    modal.bottom = Fill(text_, "hint.back");
    ui.OpenModal(modal);
}

} // namespace infinity::ui
