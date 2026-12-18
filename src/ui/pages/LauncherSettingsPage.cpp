#include "ui/pages/LauncherSettingsPage.h"

#include <algorithm>

#include "core/online/Links.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

#ifndef INFINITY_VERSION
#define INFINITY_VERSION "0.0.0"
#endif

namespace infinity::ui {

LauncherSettingsPage::LauncherSettingsPage(ILanguages &languages, IInterfaceSize &size, IAppearance &appearance, core::online::IEndpoints &endpoints,
                                           core::update::IUpdates &updates, IAppControl &app, const core::i18n::ITextCatalog &text)
    : languages_(languages), size_(size), appearance_(appearance), endpoints_(endpoints), updates_(updates), app_(app), text_(text),
      identity_(endpoints.Identity()), beholder_(endpoints.Beholder()) {}

void LauncherSettingsPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("settings", Fill(text_, "launcher.settings.title"));
    const float top = m.header, bottom = ui.H() - m.hint_bar;
    auto item = [&](const char *key, const char *title, const char *icon) {
        kit::SidebarItem i;
        i.key = key, i.title = Fill(text_, title), i.icon = icon;
        return i;
    };
    const std::vector<kit::SidebarItem> items = {item("general", "launcher.settings.cat.general", "globe"), item("looks", "launcher.settings.cat.appearance", "sun"),
                                                 item("services", "launcher.settings.cat.online", "server"), item("about", "launcher.settings.cat.about", "info")};
    const int picked = ui.Sidebar("settings.side", items, category_, kit::Rect{m.margin, top, m.margin + m.sidebar, bottom});
    if (picked >= 0) category_ = picked;
    category_ = std::clamp(category_, 0, static_cast<int>(items.size()) - 1);

    const float x0 = m.margin + m.sidebar + 1.5f + 62, x1 = ui.W() - m.margin - 60;
    ui.BeginGroup("settings.pane");
    const float off = ui.BeginScroll("settings.pane." + items[static_cast<size_t>(category_)].key, kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top - off;
    y += ui.Section(items[static_cast<size_t>(category_)].title, x0, y, x1, 30) + 8;
    switch (category_) {
    case 0: y += General(ui, x0, y, x1); break;
    case 1: y += Looks(ui, x0, y, x1); break;
    case 2: y += Services(ui, x0, y, x1); break;
    default: y += About(ui, x0, y, x1); break;
    }
    ui.EndScroll(y + off - top + 20);
    ui.EndGroup();
    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
}

// The computer's language first, then each one in its own script.
float LauncherSettingsPage::General(kit::Ui &ui, float x0, float y, float x1) {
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
    if (r.changed && index != before) languages_.Choose(index == 0 ? "" : languages[static_cast<size_t>(index - 1)].code);
    return r.h;
}

// Light or dark (the system's first, saying which it is now), then the size: automatic first (what it is here), then each percent.
float LauncherSettingsPage::Looks(kit::Ui &ui, float x0, float y, float x1) {
    const float top = y;
    using Mode = IAppearance::Mode;
    const Mode modes[] = {Mode::System, Mode::Dark, Mode::Light};
    const std::string now = Fill(text_, appearance_.SystemMode() == Mode::Light ? "launcher.settings.appearance.light" : "launcher.settings.appearance.dark");
    std::vector<std::string> names{Fill(text_, "launcher.settings.appearance.system", {{"mode", now}}), Fill(text_, "launcher.settings.appearance.dark"),
                                   Fill(text_, "launcher.settings.appearance.light")};
    int mode = static_cast<int>(std::find(std::begin(modes), std::end(modes), appearance_.Chosen()) - std::begin(modes));
    kit::RowSpec theme;
    theme.id = "settings.appearance";
    theme.icon = "moon";
    theme.label = Fill(text_, "launcher.settings.appearance");
    theme.captions.push_back({Fill(text_, "launcher.settings.appearance.caption"), 0});
    const int mode_before = mode;
    const kit::Reply tr = ui.ChoiceRow(theme, names, &mode, x0, y, x1);
    y += tr.h;
    if (tr.changed && mode != mode_before && mode >= 0 && mode < 3) appearance_.Choose(modes[mode]);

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
    return y - top;
}

// The version and its updates, then where the community is.
float LauncherSettingsPage::About(kit::Ui &ui, float x0, float y, float x1) {
    const float top = y;
    const core::update::UpdateSnapshot u = updates_.Snapshot();
    using Phase = core::update::UpdateSnapshot::Phase;
    kit::RowSpec version;
    version.id = "settings.version";
    version.icon = "info";
    version.label = Fill(text_, "launcher.settings.about.version");
    version.kind = kit::RowKind::Value;
    version.value = INFINITY_VERSION;
    std::string state;
    switch (u.phase) {
    case Phase::UpToDate: state = Fill(text_, "launcher.settings.about.latest"); break;
    case Phase::Available: state = Fill(text_, "home.update.available", {{"version", u.version}}); break;
    case Phase::Downloading: state = Fill(text_, "home.update.downloading", {{"percent", std::to_string(static_cast<int>(u.progress * 100))}}); break;
    case Phase::Ready: state = Fill(text_, "home.update.ready"); break;
    case Phase::Failed: state = Fill(text_, "home.update.failed"); break;
    case Phase::Unsupported:
    case Phase::Idle: break;
    }
    if (!state.empty()) version.captions.push_back({state, u.phase == Phase::Failed ? ui.theme.pal.warn : 0});
    version.stop = false;
    y += ui.Row(version, x0, y, x1).h;
    if (u.phase == Phase::Available) {
        kit::RowSpec install;
        install.id = "settings.update";
        install.icon = "download";
        install.label = Fill(text_, "home.update.install");
        if (ui.ActionRow(install, x0, y, x1).activated) updates_.Install();
        y += ui.theme.m.row;
    }
    auto link = [&](const char *id, const char *icon, const char *key, std::string_view url) {
        kit::RowSpec row;
        row.id = id;
        row.icon = icon;
        row.label = Fill(text_, key);
        row.subtitle = std::string(url);
        row.kind = kit::RowKind::Chevron;
        if (ui.ActionRow(row, x0, y, x1).activated) app_.OpenUrl(std::string(url));
        y += ui.theme.m.row;
    };
    link("settings.discord", "brand.discord", "launcher.settings.about.discord", core::online::kDiscordInvite);
    link("settings.github", "brand.github", "launcher.settings.about.github", core::online::kGitHub);
    link("settings.releases", "package", "launcher.settings.about.releases", core::online::kLauncherReleases);
    // the legal notices: the launcher's license and source, then the npln core's (its attribution line as written)
    auto legal = [&](const char *id, const char *icon, std::string label, std::string_view url, std::vector<std::string> notes) {
        kit::RowSpec row;
        row.id = id;
        row.icon = icon;
        row.label = std::move(label);
        row.subtitle = std::string(url);
        row.kind = kit::RowKind::Chevron;
        for (std::string &n : notes) row.captions.push_back({std::move(n), 0});
        const kit::Reply r = ui.ActionRow(row, x0, y, x1);
        if (r.activated) app_.OpenUrl(std::string(url));
        y += r.h;
    };
    legal("settings.source", "file", Fill(text_, "launcher.settings.about.source"), core::online::kLauncherSource,
          {Fill(text_, "mods.license", {{"license", "GNU GPL-3.0"}})});
    legal("settings.npln", "info", "NobodyPlaysLonelyNow", core::online::kNplnSource,
          {std::string(core::online::kNplnAttribution),
           Fill(text_, "mods.license", {{"license", "GNU AGPL-3.0-or-later + ADDITIONAL-TERMS.md"}})});
    legal("settings.notices", "file", Fill(text_, "launcher.settings.about.notices"), core::online::kThirdPartyNotices,
          {"SDL3, libarchive, zlib, liblzma (xz), libsmb2, yyjson, stb_image, qrcodegen, Noto"});
    return y - top;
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

float LauncherSettingsPage::Services(kit::Ui &ui, float x0, float y, float x1) {
    const float top = y;
    const bool community_identity = !core::online::IsOfficialIdentity(endpoints_.Identity());
    const bool community_beholder = !core::online::IsOfficialBeholder(endpoints_.Beholder());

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
