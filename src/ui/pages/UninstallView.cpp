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
    const core::games::GameDescriptor *game = games_.Catalog().Find(game_id);
    listed_ = games_.Find(game_id) != nullptr;
    if (!game || (!listed_ && !games_.LeftBehind(game_id))) return;
    game_id_ = game_id;
    game_name_ = game->Name();
    preview_ = games_.PreviewUninstall(game_id);
    choices_ = {.install = preview_.owner == core::games::LibraryEntry::Origin::Infinity};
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
    const float pad = 40, buttons = kit::ButtonSpec{}.height + 24; // the two buttons stay in sight, whatever scrolls over them
    spec.height = m.header + 24 + height_ + buttons + pad;
    const kit::Rect area = ui.BeginDrawer(spec);
    const float x0 = area.x0 + 52, x1 = area.x1 - 52, top = area.y0 + m.header + 24;
    ui.BeginGroup("addgame.uninstall.group");
    const float off = ui.BeginScroll("addgame.uninstall.scroll", kit::Rect{x0 - 24, top, x1 + 24, area.y1 - pad - buttons});
    uninstall_ = false;
    const float h = Content(ui, preview_, x0, top - off, x1);
    ui.EndScroll(h);
    Buttons(ui, preview_, area.y1 - pad - buttons + 24, x1);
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
    // whose the folder is: "" Infinity's own; the others' stay unless chosen
    using Origin = core::games::LibraryEntry::Origin;
    const std::string owner = p.owner == Origin::Infinity ? "" : p.owner == Origin::RecompLauncher ? "recomplauncher" : "picked";
    const bool keeps_folder = !owner.empty() && !choices_.install;
    const std::string install = core::platform::ToUtf8(p.install);
    y += ui.Note(Fill(text_, keeps_folder ? "add.uninstall.body." + owner : "add.uninstall.body", {{"path", install}}), x0, y, x1) + 12;
    const bool blocked = !p.blocker.empty();
    if (blocked) y += ui.Note(Fill(text_, "add.uninstall.blocked." + p.blocker), x0, y, x1, pal.warn) + 12;
    y += 8;

    const auto toggle = [&](kit::RowSpec row, bool &choice) {
        bool on = row.enabled && choice;
        const kit::Reply r = ui.ToggleRow(row, &on, x0 - 12, y, x1 + 12);
        if (r.changed && row.enabled) choice = on;
        y += r.h + 8;
    };

    // the install, with the game's data in it
    kit::RowSpec files;
    files.id = "addgame.uninstall.folder";
    files.icon = "folder";
    files.label = Fill(text_, owner.empty() ? "add.uninstall.files" : "add.uninstall." + owner);
    files.enabled = !blocked;
    if (owner.empty()) files.captions.push_back({Fill(text_, "add.uninstall.files.caption")});
    else files.captions.push_back({Fill(text_, "add.uninstall." + owner + ".caption"), pal.warn});
    toggle(files, choices_.install);

    // the saves, and the settings: every path, as what is ticked is what goes
    const auto player_files = [&](const std::string &name, const char *icon, const std::vector<std::filesystem::path> &paths, const std::string &blocker, bool &choice) {
        kit::RowSpec row;
        row.id = "addgame.uninstall." + name;
        row.icon = icon;
        row.label = Fill(text_, "add.uninstall." + name);
        row.enabled = !blocked && blocker.empty();
        if (!blocker.empty()) {
            row.captions.push_back({Fill(text_, "add.uninstall." + name + "." + blocker)});
        } else {
            for (const auto &path : paths) row.captions.push_back({core::platform::ToUtf8(path)});
            if (!choice) row.captions.push_back({Fill(text_, "add.uninstall." + name + ".kept")});
        }
        toggle(row, choice);
    };
    player_files("saves", "star", p.saves, p.saves_blocker, choices_.saves);
    player_files("settings", "settings", p.settings, p.settings_blocker, choices_.settings);

    // the file the setup was given; one kept in the game's folder goes or stays with it
    kit::RowSpec copy;
    copy.id = "addgame.uninstall.copy";
    copy.icon = "file";
    copy.label = Fill(text_, "add.uninstall.copy");
    copy.enabled = !blocked && p.copy_blocker.empty();
    if (!p.copy_blocker.empty() && (p.copy_blocker != "kept" || choices_.install)) copy.captions.push_back({Fill(text_, "add.uninstall.copy." + p.copy_blocker)});
    if (!p.copy.empty()) copy.captions.push_back({core::platform::ToUtf8(p.copy)});
    if (p.copy_on_network && copy.enabled) copy.captions.push_back({Fill(text_, "add.uninstall.copy.network"), pal.warn});
    toggle(copy, choices_.copy);
    return y - top;
}

// Cancel and Uninstall, at the right.
void UninstallView::Buttons(kit::Ui &ui, const core::games::UninstallPreview &p, float y, float x1) {
    kit::ButtonSpec go;
    go.id = "addgame.uninstall.go";
    go.icon = "trash";
    const bool some = choices_.install || choices_.saves || choices_.settings || choices_.copy;
    go.label = Fill(text_, some || !listed_ ? "add.uninstall.confirm" : "game.remove"); // with nothing chosen it only leaves Home
    go.kind = kit::ButtonKind::Danger;
    go.enabled = p.blocker.empty() && (some || listed_);
    kit::ButtonSpec cancel;
    cancel.id = "addgame.uninstall.cancel";
    cancel.label = Fill(text_, "common.cancel");
    const float gx = x1 - ui.ButtonWidth(go), cx = gx - 20 - ui.ButtonWidth(cancel);
    const bool cancelled = ui.Button(cancel, cx, y).activated;
    if (ui.Button(go, gx, y).activated && go.enabled) uninstall_ = true;
    if (cancelled) Close();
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
