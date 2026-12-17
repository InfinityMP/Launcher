#include "ui/pages/GameSettingsPage.h"

#include <cmath>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

GameSettingsPage::GameSettingsPage(core::games::IGameService &games, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : games_(games), selection_(selection), text_(text) {}

void GameSettingsPage::OnEnter() {
    settings_.reset();
    error_.clear();
    slides_.clear();
    games_.Refresh();
    const core::games::LibraryGame *g = games_.Find(selection_.game_id);
    if (!g || !g->facts.game) return;
    name_ = g->facts.game->Name();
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
    const float x0 = 160, x1 = ui.W() - 160, top = m.header, bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("gamesettings.list", kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top + 10 - off;
    if (!error_.empty()) y += ui.Note(error_, x0, y + 20, x1, ui.theme.pal.warn) + 20;
    if (settings_) {
        std::string group = "\x01"; // none shown yet
        bool any_advanced = false;
        for (const core::games::SettingView &view : settings_->Views()) {
            const auto &s = *view.setting;
            if (s.advanced) any_advanced = true;
            if (s.advanced && !advanced_) continue;
            if (s.group != group) {
                group = s.group;
                y += ui.Section(group.empty() ? Fill(text_, "settings.general") : group, x0, y, x1, 30) + 8;
            }
            y += Setting(ui, view, x0, y, x1);
        }
        if (any_advanced) {
            kit::RowSpec more;
            more.id = "gamesettings.advanced";
            more.label = Fill(text_, "settings.advanced");
            y += 20;
            y += ui.ToggleRow(more, &advanced_, x0, y, x1).h;
        }
        std::string error;
        if (settings_->Dirty() && !settings_->Save(&error)) error_ = Fill(text_, "settings.error", {{"detail", error}});
    }
    ui.EndScroll(y + off - top + 40);
    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}});
}

float GameSettingsPage::Setting(kit::Ui &ui, const core::games::SettingView &view, float x0, float y, float x1) {
    const auto &s = *view.setting;
    if (s.slider) {
        kit::RangeSpec range;
        range.id = "gamesettings." + s.id;
        range.label = s.label;
        range.min = static_cast<float>(s.slider->min);
        range.max = static_cast<float>(s.slider->max);
        range.step = static_cast<float>(s.slider->step > 0 ? s.slider->step : (s.slider->max - s.slider->min) / 100);
        range.enabled = view.enabled;
        range.dot = view.changed;
        if (!s.help.empty()) range.captions.push_back({s.help, 0});
        auto it = slides_.find(s.id);
        if (it == slides_.end()) it = slides_.emplace(s.id, static_cast<float>(view.number.value_or(s.slider->min))).first;
        if (!view.number && !view.raw.empty()) range.value_text = view.raw; // set elsewhere, not a number we know
        const kit::Reply r = ui.RangeRow(range, &it->second, x0, y, x1);
        if (r.changed) settings_->Slide(s.id, it->second);
        return r.h;
    }
    std::vector<std::string> options;
    for (const auto &c : s.choices) options.push_back(c.label);
    int index = view.choice;
    if (index < 0) { // a value from the game's own menu: shown, kept until the player picks another
        options.push_back(Fill(text_, "settings.custom", {{"value", "…"}}));
        index = static_cast<int>(options.size()) - 1;
    }
    kit::RowSpec row;
    row.id = "gamesettings." + s.id;
    row.label = s.label;
    row.enabled = view.enabled;
    row.dot = view.changed;
    if (!s.help.empty()) row.captions.push_back({s.help, 0});
    const int before = index;
    const kit::Reply r = ui.ChoiceRow(row, options, &index, x0, y, x1);
    if (r.changed && index != before && index < static_cast<int>(s.choices.size())) settings_->Choose(s.id, index);
    return r.h;
}

} // namespace infinity::ui
