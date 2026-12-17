#include "ui/pages/SettingRows.h"

#include <algorithm>
#include <cctype>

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

std::string ManifestWord(const core::i18n::ITextCatalog &text, const std::string &word) {
    if (word.empty()) return word;
    const auto found = text.Find(word);
    return found ? std::string(*found) : word;
}

float SettingRow(kit::Ui &ui, core::games::GameSettings &settings, const core::games::SettingView &view,
                 const core::i18n::ITextCatalog &text, std::map<std::string, float> &slides, const std::string &id_prefix, float x0,
                 float y, float x1) {
    const auto &s = *view.setting;
    const std::string label = ManifestWord(text, s.label), help = ManifestWord(text, s.help);
    if (s.slider) {
        kit::RangeSpec range;
        range.id = id_prefix + s.id;
        range.label = label;
        range.min = static_cast<float>(s.slider->min);
        range.max = static_cast<float>(s.slider->max);
        range.step = static_cast<float>(s.slider->step > 0 ? s.slider->step : (s.slider->max - s.slider->min) / 100);
        range.enabled = view.enabled;
        range.dot = view.changed;
        if (!help.empty()) range.captions.push_back({help, 0});
        auto it = slides.find(s.id);
        if (it == slides.end()) it = slides.emplace(s.id, static_cast<float>(view.number.value_or(s.slider->min))).first;
        if (!view.number && !view.raw.empty()) range.value_text = view.raw; // set elsewhere, not a number we know
        const kit::Reply r = ui.RangeRow(range, &it->second, x0, y, x1);
        if (r.changed) settings.Slide(s.id, it->second);
        return r.h;
    }
    if (const int on = OnChoice(s); on >= 0 && view.choice >= 0) { // a switch: a toggle (a value of the game's own stays a choice)
        kit::RowSpec row;
        row.id = id_prefix + s.id;
        row.label = label;
        row.enabled = view.enabled;
        row.dot = view.changed;
        if (!help.empty()) row.captions.push_back({help, 0});
        bool value = view.choice == on;
        const kit::Reply r = ui.ToggleRow(row, &value, x0, y, x1);
        if (r.changed && row.enabled) settings.Choose(s.id, value ? on : 1 - on);
        return r.h;
    }
    std::vector<std::string> options;
    for (const auto &c : s.choices) options.push_back(ManifestWord(text, c.label));
    int index = view.choice;
    if (index < 0) { // a value from the game's own menu: shown, kept until the player picks another
        options.push_back(Fill(text, "settings.custom", {{"value", "…"}}));
        index = static_cast<int>(options.size()) - 1;
    }
    kit::RowSpec row;
    row.id = id_prefix + s.id;
    row.label = label;
    row.enabled = view.enabled;
    row.dot = view.changed;
    if (!help.empty()) row.captions.push_back({help, 0});
    const int before = index;
    const kit::Reply r = ui.ChoiceRow(row, options, &index, x0, y, x1);
    if (r.changed && index != before && index < static_cast<int>(s.choices.size())) settings.Choose(s.id, index);
    return r.h;
}

} // namespace infinity::ui
