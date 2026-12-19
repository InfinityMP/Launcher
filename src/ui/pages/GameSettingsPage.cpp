#include "ui/pages/GameSettingsPage.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"
#include "ui/pages/SettingRows.h"

namespace infinity::ui {

GameSettingsPage::GameSettingsPage(core::games::IGameService &games, GameSelection &selection, const core::i18n::ITextCatalog &text,
                                   const core::i18n::IGameTexts &game_texts, IInputCapture &input)
    : games_(games), selection_(selection), text_(text), game_texts_(game_texts), bindings_(input, text) {}

void GameSettingsPage::OnEnter() {
    settings_.reset();
    error_.clear();
    game_id_.clear();
    slides_.clear();
    if (selection_.game_id != shown_game_) category_ = 0, shown_game_ = selection_.game_id;
    games_.Refresh();
    const core::games::LibraryGame *g = games_.Find(selection_.game_id);
    if (!g || !g->facts.game) return;
    name_ = g->facts.game->Name();
    game_id_ = g->facts.game->Id();
    if (!g->facts.installed) {
        error_ = Fill(text_, "settings.not_installed");
        return;
    }
    std::string error;
    settings_ = core::games::GameSettings::Load(g->facts, &error);
    if (!settings_) error_ = Fill(text_, "settings.error", {{"detail", error}});
}

void GameSettingsPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("settings", Fill(text_, "settings.title", {{"game", name_}}));
    const float top = m.header, bottom = ui.H() - m.hint_bar;
    const std::vector<core::games::ManifestGroup> groups = settings_ ? settings_->Groups() : std::vector<core::games::ManifestGroup>{};
    if (groups.empty()) { // nothing to set, or the file cannot be read: what is wrong, across the page
        float y = top + 30;
        if (!error_.empty()) y += ui.Note(error_, 160, y, ui.W() - 160, ui.theme.pal.warn);
        else ui.Note(Fill(text_, "settings.none"), 160, y, ui.W() - 160);
        ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}});
        return;
    }

    // [categories | the chosen one's settings], as the launcher's own settings and the recomps' menus
    const std::shared_ptr<const core::i18n::ITextCatalog> own = game_texts_.For(game_id_); // asked each frame: a language switch shows
    const core::games::ManifestText words(own.get(), text_);
    std::vector<kit::SidebarItem> items;
    for (const core::games::ManifestGroup &g : groups) {
        kit::SidebarItem item;
        item.key = g.name;
        item.title = words.Group(g);
        item.icon = g.icon.empty() ? "settings" : g.icon;
        items.push_back(std::move(item));
    }
    if (const std::string asked = std::exchange(selection_.tab, {}); !asked.empty()) // the category to open with
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i].key == asked) category_ = static_cast<int>(i);
    category_ = std::clamp(category_, 0, static_cast<int>(items.size()) - 1);
    const int picked = ui.Sidebar("gamesettings.side", items, category_, kit::Rect{m.margin, top, m.margin + m.sidebar, bottom});
    if (picked >= 0) category_ = picked;
    if (ui.Pressed(kit::Pad::LB)) category_ = (category_ + static_cast<int>(items.size()) - 1) % static_cast<int>(items.size());
    if (ui.Pressed(kit::Pad::RB)) category_ = (category_ + 1) % static_cast<int>(items.size());
    const kit::SidebarItem &shown = items[static_cast<size_t>(category_)];

    const float x0 = m.margin + m.sidebar + 1.5f + 62, x1 = ui.W() - m.margin - 60;
    ui.BeginGroup("gamesettings.pane");
    const float off = ui.BeginScroll("gamesettings.pane." + shown.key, kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top - off;
    y += ui.Section(shown.title, x0, y, x1, 30) + 8;
    if (!error_.empty()) y += ui.Note(error_, x0, y + 10, x1, ui.theme.pal.warn) + 20;
    bool any_advanced = false;
    const std::vector<core::games::SettingView> views = settings_->Views();
    if (std::any_of(views.begin(), views.end(), [&](const auto &v) { return v.setting->bind && v.setting->group == shown.key; }))
        y += bindings_.Rows(ui, *settings_, views, words, x0, y, x1);
    for (const core::games::SettingView &view : views) {
        const auto &s = *view.setting;
        if (s.group != shown.key || s.bind) continue;
        if (s.advanced) any_advanced = true;
        if (s.advanced && !advanced_) continue;
        y += SettingRow(ui, *settings_, view, words, text_, slides_, "gamesettings.", x0, y, x1);
    }
    if (any_advanced) {
        kit::RowSpec more;
        more.id = "gamesettings.advanced." + shown.key;
        more.label = Fill(text_, "settings.advanced");
        y += 20;
        y += ui.ToggleRow(more, &advanced_, x0, y, x1).h;
    }
    std::string error;
    if (settings_->Dirty() && !settings_->Save(&error)) error_ = Fill(text_, "settings.error", {{"detail", error}});
    ui.EndScroll(y + off - top + 40);
    ui.EndGroup();
    ui.HintBar({{kit::Pad::LB, ""}, {kit::Pad::RB, Fill(text_, "settings.categories")}, {kit::Pad::Back, Fill(text_, "hint.back")}});
}

} // namespace infinity::ui
