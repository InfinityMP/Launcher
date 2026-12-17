#include "ui/pages/LauncherSettingsPage.h"

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

void LauncherSettingsPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("settings", Fill(text_, "launcher.settings.title"));
    const float x0 = 160, x1 = ui.W() - 160, top = m.header, bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("settings.list", kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top + 10 - off;

    // the computer's language first, then each one in its own script
    const std::vector<LanguageOption> languages = languages_.Options();
    std::vector<std::string> options{Fill(text_, "launcher.settings.language.system", {{"language", languages_.SystemName()}})};
    int index = 0;
    for (size_t i = 0; i < languages.size(); ++i) {
        options.push_back(languages[i].name);
        if (languages[i].code == languages_.Chosen()) index = static_cast<int>(i) + 1;
    }
    kit::RowSpec row;
    row.id = "settings.language";
    row.icon = "globe";
    row.label = Fill(text_, "launcher.settings.language");
    row.captions.push_back({Fill(text_, "launcher.settings.language.caption"), 0});
    const int before = index;
    const kit::Reply r = ui.ChoiceRow(row, options, &index, x0, y, x1);
    y += r.h;
    if (r.changed && index != before) languages_.Choose(index == 0 ? "" : languages[static_cast<size_t>(index - 1)].code);
    ui.EndScroll(y + off - top + 20);

    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
}

} // namespace infinity::ui
