#include "ui/pages/GameSettingsPage.h"

#include <algorithm>
#include <cmath>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// 1 for a word that means on, 0 for one that means off, -1 for anything else.
int Truth(const std::string &word) {
    const std::string w = Lower(word);
    if (w == "1" || w == "true" || w == "on" || w == "yes" || w == "enabled") return 1;
    if (w == "0" || w == "false" || w == "off" || w == "no" || w == "disabled") return 0;
    return -1;
}

// A setting that is a switch (as the recomps' own menus draw it, a toggle): two choices named Off and On, whatever they
// write; or two that write one key off and on ("0"/"1", "false"/"true") with On named as the setting ("Fullscreen" of
// Fullscreen). Two named ways ("Windowed / Fullscreen" of Window mode, "Auto / Manual") stay a choice. Which choice is
// On, or -1 for a setting that is a real choice.
int OnChoice(const core::games::ManifestSetting &s) {
    if (s.choices.size() != 2) return -1;
    const auto &a = s.choices[0], &b = s.choices[1];
    if (const int la = Truth(a.label), lb = Truth(b.label); la >= 0 && lb >= 0 && la != lb) return la == 1 ? 0 : 1;
    if (a.set.size() != 1 || b.set.size() != 1 || a.set.begin()->first != b.set.begin()->first) return -1;
    const int ta = Truth(a.set.begin()->second), tb = Truth(b.set.begin()->second);
    if (ta < 0 || tb < 0 || ta == tb) return -1;
    const int on = ta == 1 ? 0 : 1;
    return Lower(s.choices[static_cast<size_t>(on)].label) == Lower(s.label) ? on : -1;
}

} // namespace

GameSettingsPage::GameSettingsPage(core::games::IGameService &games, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : games_(games), selection_(selection), text_(text) {}

void GameSettingsPage::OnEnter() {
    settings_.reset();
    error_.clear();
    slides_.clear();
    if (selection_.game_id != shown_game_) category_ = 0, shown_game_ = selection_.game_id;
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
    std::vector<kit::SidebarItem> items;
    for (const core::games::ManifestGroup &g : groups) {
        kit::SidebarItem item;
        item.key = g.name;
        item.title = g.name.empty() ? Fill(text_, "settings.general") : g.name;
        item.icon = g.icon.empty() ? "settings" : g.icon;
        items.push_back(std::move(item));
    }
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
    for (const core::games::SettingView &view : settings_->Views()) {
        const auto &s = *view.setting;
        if (s.group != shown.key) continue;
        if (s.advanced) any_advanced = true;
        if (s.advanced && !advanced_) continue;
        y += Setting(ui, view, x0, y, x1);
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
    if (const int on = OnChoice(s); on >= 0 && view.choice >= 0) { // a switch: a toggle (a value of the game's own stays a choice)
        kit::RowSpec row;
        row.id = "gamesettings." + s.id;
        row.label = s.label;
        row.enabled = view.enabled;
        row.dot = view.changed;
        if (!s.help.empty()) row.captions.push_back({s.help, 0});
        bool value = view.choice == on;
        const kit::Reply r = ui.ToggleRow(row, &value, x0, y, x1);
        if (r.changed && row.enabled) settings_->Choose(s.id, value ? on : 1 - on);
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
