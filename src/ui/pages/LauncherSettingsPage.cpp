#include "ui/pages/LauncherSettingsPage.h"

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

LauncherSettingsPage::LauncherSettingsPage(ILanguages &languages, IInterfaceSize &size, core::online::IEndpoints &endpoints, IAppControl &app,
                                           const core::i18n::ITextCatalog &text)
    : languages_(languages), size_(size), endpoints_(endpoints), app_(app), identity_(endpoints.Identity()), beholder_(endpoints.Beholder()),
      text_(text) {}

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

    // the size: automatic first (what it is here), then each percent
    const std::vector<int> sizes = size_.Options();
    std::vector<std::string> size_names{Fill(text_, "launcher.settings.size.auto", {{"percent", std::to_string(size_.Automatic())}})};
    int size_index = 0;
    for (size_t i = 0; i < sizes.size(); ++i) {
        size_names.push_back(std::to_string(sizes[i]) + "%");
        if (sizes[i] == size_.Chosen()) size_index = static_cast<int>(i) + 1;
    }
    kit::RowSpec size;
    size.id = "settings.size";
    size.icon = "monitor";
    size.label = Fill(text_, "launcher.settings.size");
    size.captions.push_back({Fill(text_, "launcher.settings.size.caption"), 0});
    const int size_before = size_index;
    const kit::Reply sr = ui.ChoiceRow(size, size_names, &size_index, x0, y, x1);
    y += sr.h;
    if (sr.changed && size_index != size_before) size_.Choose(size_index == 0 ? 0 : sizes[static_cast<size_t>(size_index - 1)]);
    y += Advanced(ui, x0, y, x1);
    ui.EndScroll(y + off - top + 20);

    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
}

// The services: each an address the keyboard edits; a community one marked, its tip saying so. A new Identity
// Provider is asked about first: the launcher starts again with it, and the player signs in there.
void LauncherSettingsPage::Invalid(kit::Ui &ui) const {
    kit::ToastSpec toast;
    toast.title = Fill(text_, "launcher.settings.invalid");
    toast.icon = "warning";
    toast.kind = kit::ToastKind::Warning;
    ui.Toast(toast);
}

float LauncherSettingsPage::Advanced(kit::Ui &ui, float x0, float y, float x1) {
    const float top = y;
    const bool community_identity = !core::online::IsOfficialIdentity(endpoints_.Identity());
    const bool community_beholder = !core::online::IsOfficialBeholder(endpoints_.Beholder());
    y += ui.Section(Fill(text_, "launcher.settings.advanced"), x0, y, x1);

    auto service = [&](const char *id, const char *key, std::string &value, bool community) {
        kit::TextSpec field;
        field.id = id;
        field.label = Fill(text_, key);
        field.title = Fill(text_, key);
        field.placeholder = std::string(id == std::string("settings.identity") ? core::online::kOfficialIdentity : core::online::kOfficialBeholder);
        field.max_length = 200;
        field.field_width = 620;
        field.captions.push_back({Fill(text_, std::string(key) + ".caption"), 0});
        if (community)
            field.captions.push_back({Fill(text_, "launcher.settings.community.tip", {{"service", value}}), ui.theme.pal.warn});
        const kit::Reply r = ui.TextRow(field, &value, x0, y, x1);
        y += r.h;
        return r.changed;
    };
    if (service("settings.identity", "launcher.settings.identity", identity_, community_identity)) {
        const std::string typed = core::online::NormalizeServiceUrl(identity_.empty() ? core::online::kOfficialIdentity : identity_);
        if (typed.empty()) {
            Invalid(ui);
            identity_ = endpoints_.Identity();
        } else if (typed != endpoints_.Identity()) {
            pending_identity_ = typed;
            kit::ModalSpec modal;
            modal.id = "settings.restart";
            modal.title = Fill(text_, "launcher.settings.restart.title");
            modal.body = Fill(text_, "launcher.settings.restart.body", {{"service", typed}});
            kit::ModalAction restart;
            restart.label = Fill(text_, "launcher.settings.restart.confirm");
            restart.kind = kit::ButtonKind::Primary;
            modal.actions = {restart};
            modal.bottom = Fill(text_, "common.cancel");
            ui.OpenModal(modal);
        }
    }
    if (const auto r = ui.PollModal("settings.restart"); r.state == kit::ModalResult::Action && r.index == 0) {
        endpoints_.SetIdentity(pending_identity_);
        app_.RequestRestart();
    } else if (r.state != kit::ModalResult::None) {
        identity_ = endpoints_.Identity(); // kept as it was
    }
    if (service("settings.beholder", "launcher.settings.beholder", beholder_, community_beholder)) {
        if (!endpoints_.SetBeholder(beholder_)) Invalid(ui);
        beholder_ = endpoints_.Beholder();
    }
    return y - top;
}

} // namespace infinity::ui
