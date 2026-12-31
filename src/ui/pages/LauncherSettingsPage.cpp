#include "ui/pages/LauncherSettingsPage.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "core/platform/Paths.h"

#include "core/online/Links.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

LauncherSettingsPage::LauncherSettingsPage(ILanguages &languages, IInterfaceSize &size, IAppearance &appearance, core::online::IEndpoints &endpoints,
                                           core::update::IUpdates &updates, IAppControl &app, IDataFolder &data, core::games::IGameService &games,
                                           IBackground &background, core::online::AlertSettings alerts, core::online::DiscordStatus discord, const core::i18n::ITextCatalog &text)
    : languages_(languages), size_(size), appearance_(appearance), endpoints_(endpoints), updates_(updates), app_(app), data_(data),
      games_(games), background_(background), alerts_(alerts), discord_(discord), text_(text),
      identity_(endpoints.Identity()), beholder_(endpoints.Beholder()), drive_(endpoints.FileDrive()) {}

void LauncherSettingsPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("settings", Fill(text_, "launcher.settings.title"));
    const float top = m.header, bottom = ui.H() - m.hint_bar;
    auto item = [&](const char *key, const char *title, const char *icon) {
        kit::SidebarItem i;
        i.key = key, i.title = Fill(text_, title), i.icon = icon;
        return i;
    };
    const std::vector<kit::SidebarItem> items = {item("general", "launcher.settings.cat.general", "globe"), item("alerts", "launcher.settings.cat.alerts", "bell"), item("looks", "launcher.settings.cat.appearance", "sun"),
                                                 item("services", "launcher.settings.cat.online", "server"), item("data", "launcher.settings.cat.data", "folder"),
                                                 item("about", "launcher.settings.cat.about", "info")};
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
    case 1: y += Alerts(ui, x0, y, x1); break;
    case 2: y += Looks(ui, x0, y, x1); break;
    case 3: y += Services(ui, x0, y, x1); break;
    case 4: y += Data(ui, x0, y, x1); break;
    default: y += About(ui, x0, y, x1); break;
    }
    ui.EndScroll(y + off - top + 20);
    ui.EndGroup();
    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
}

// The computer's language first, then each one in its own script; then the launcher without its window, and what Discord shows.
float LauncherSettingsPage::General(kit::Ui &ui, float x0, float y, float x1) {
    const float top = y;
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
    y += r.h;
    if (background_.HasTray()) {
        const std::vector<std::string> ways{Fill(text_, "launcher.settings.close.tray"), Fill(text_, "launcher.settings.close.quit")};
        int way = background_.ClosesToTray() ? 0 : 1;
        kit::RowSpec close;
        close.id = "settings.close";
        close.icon = "close";
        close.label = Fill(text_, "launcher.settings.close");
        close.captions.push_back({Fill(text_, "launcher.settings.close.caption"), 0});
        const kit::Reply c = ui.ChoiceRow(close, ways, &way, x0, y, x1);
        if (c.changed) background_.CloseToTray(way == 0);
        y += c.h;
    }
    if (background_.CanStartWithSystem()) {
        bool on = background_.StartsWithSystem();
        kit::RowSpec start;
        start.id = "settings.autostart";
        start.icon = "monitor";
        start.label = Fill(text_, "launcher.settings.autostart");
        start.captions.push_back({Fill(text_, background_.HasTray() ? "launcher.settings.autostart.caption" : "launcher.settings.autostart.caption.window"), 0});
        const kit::Reply s = ui.ToggleRow(start, &on, x0, y, x1);
        if (s.changed) background_.StartWithSystem(on);
        y += s.h;
    }
    bool shown = discord_.On();
    kit::RowSpec discord;
    discord.id = "settings.discord";
    discord.icon = "gamepad";
    discord.label = Fill(text_, "launcher.settings.discord");
    discord.captions.push_back({Fill(text_, "launcher.settings.discord.caption"), 0});
    const kit::Reply d = ui.ToggleRow(discord, &shown, x0, y, x1);
    if (d.changed) discord_.Turn(shown);
    y += d.h;
    return y - top;
}

// Whether the player is told of their friends' invitations and of the lobbies that open, when not, and in which of their games.
float LauncherSettingsPage::Alerts(kit::Ui &ui, float x0, float y, float x1) {
    const float top = y;
    bool friends = alerts_.OfFriends();
    kit::RowSpec invited;
    invited.id = "settings.alerts.friends";
    invited.icon = "friends";
    invited.label = Fill(text_, "launcher.settings.alerts.friends");
    invited.captions.push_back({Fill(text_, "launcher.settings.alerts.friends.caption"), 0});
    const kit::Reply f = ui.ToggleRow(invited, &friends, x0, y, x1);
    y += f.h;
    if (f.changed) alerts_.TurnFriends(friends);
    bool on = alerts_.On();
    kit::RowSpec all;
    all.id = "settings.alerts";
    all.icon = "bell";
    all.label = Fill(text_, "launcher.settings.alerts");
    all.captions.push_back({Fill(text_, "launcher.settings.alerts.caption"), 0});
    const kit::Reply a = ui.ToggleRow(all, &on, x0, y, x1);
    y += a.h;
    if (a.changed) alerts_.Turn(on);
    if (!on && !friends) return y - top;

    static constexpr std::pair<int, int> kHours[] = {{21, 7}, {22, 8}, {23, 8}, {0, 8}, {0, 10}};
    std::vector<std::string> names{Fill(text_, "launcher.settings.alerts.quiet.never")}, hours{""};
    int index = 0;
    for (const auto &[from, until] : kHours) {
        hours.push_back(std::to_string(from) + "-" + std::to_string(until));
        names.push_back(Fill(text_, "launcher.settings.alerts.quiet.hours", {{"from", std::to_string(from) + ":00"}, {"until", std::to_string(until) + ":00"}}));
        if (hours.back() == alerts_.Quiet()) index = static_cast<int>(hours.size()) - 1;
    }
    kit::RowSpec quiet;
    quiet.id = "settings.alerts.quiet";
    quiet.icon = "moon";
    quiet.label = Fill(text_, "launcher.settings.alerts.quiet");
    quiet.captions.push_back({Fill(text_, "launcher.settings.alerts.quiet.caption"), 0});
    const kit::Reply q = ui.ChoiceRow(quiet, names, &index, x0, y, x1);
    y += q.h;
    if (q.changed && index >= 0 && static_cast<size_t>(index) < hours.size()) alerts_.KeepQuiet(hours[static_cast<size_t>(index)]);

    bool first = true;
    for (const core::games::LibraryGame &g : games_.Games()) {
        if (!on || !g.facts.game || g.facts.game->infinity.server_game.empty()) continue;
        if (std::exchange(first, false)) y += ui.Section(Fill(text_, "launcher.settings.alerts.games"), x0, y, x1);
        bool wanted = alerts_.Wants(g.entry.game_id);
        kit::RowSpec row;
        row.id = "settings.alerts." + g.entry.game_id;
        row.label = g.facts.game->Name();
        const kit::Reply r = ui.ToggleRow(row, &wanted, x0, y, x1);
        y += r.h;
        if (r.changed) alerts_.Want(g.entry.game_id, wanted);
    }
    return y - top;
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
    version.value = updates_.Current();
    std::string state;
    switch (u.phase) {
    case Phase::UpToDate: state = Fill(text_, "launcher.settings.about.latest"); break;
    case Phase::Available: state = Fill(text_, "home.update.available", {{"version", u.version}}); break;
    case Phase::Downloading: state = Fill(text_, "home.update.downloading", {{"percent", std::to_string(static_cast<int>(u.progress * 100))}}); break;
    case Phase::Ready: state = Fill(text_, "home.update.ready"); break;
    case Phase::Failed: state = Fill(text_, u.error == "NOT_FOUND" ? "launcher.settings.about.typed.none" : "home.update.failed", {{"version", u.version}}); break;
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
    // a version typed: downloaded from its release straight away, without GitHub's API (whose limit may be spent)
    if (u.phase != Phase::Downloading && u.phase != Phase::Ready && u.phase != Phase::Unsupported) {
        kit::TextSpec field;
        field.id = "settings.update.typed";
        field.label = Fill(text_, "launcher.settings.about.typed");
        field.title = Fill(text_, "launcher.settings.about.typed");
        field.placeholder = updates_.Current();
        field.max_length = 40;
        field.field_width = 240;
        field.captions.push_back({Fill(text_, "launcher.settings.about.typed.caption"), 0});
        const kit::Reply r = ui.TextRow(field, &typed_version_, x0, y, x1);
        y += r.h;
        if (r.changed && !typed_version_.empty()) {
            updates_.InstallVersion(typed_version_);
            typed_version_.clear();
        }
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
        field.placeholder = std::string(id == std::string("settings.identity") ? core::online::OfficialIdentity() : core::online::OfficialBeholder());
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
        const std::string typed = core::online::NormalizeServiceUrl(identity_.empty() ? core::online::OfficialIdentity() : identity_);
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
    // the player's file drive: where setting a game up looks for its files first
    kit::TextSpec drive;
    drive.id = "settings.drive";
    drive.label = Fill(text_, "launcher.settings.drive");
    drive.title = Fill(text_, "launcher.settings.drive");
    drive.placeholder = "http://192.168.1.10:8080/drive.json";
    drive.max_length = 300;
    drive.field_width = 620;
    drive.captions.push_back({Fill(text_, "launcher.settings.drive.caption"), 0});
    if (const kit::Reply r = ui.TextRow(drive, &drive_, x0, y, x1); y += r.h, r.changed) {
        if (!endpoints_.SetFileDrive(drive_)) Invalid(ui);
        drive_ = endpoints_.FileDrive();
    }
    return y - top;
}

namespace {

std::string Size(uint64_t bytes) {
    char text[32];
    if (bytes >= (1ull << 30)) std::snprintf(text, sizeof text, "%.1f GB", static_cast<double>(bytes) / (1ull << 30));
    else std::snprintf(text, sizeof text, "%.0f MB", static_cast<double>(bytes) / (1ull << 20));
    return text;
}

} // namespace

// The launcher's data: its folder (opened in the system's file manager), and a move beside the launcher (portable) or
// back to the user's folder, done at the next start. Then the library: its folder, and a move of every game in it to
// another folder (picked in the explorer), as Steam moves a library, with its progress.
float LauncherSettingsPage::Data(kit::Ui &ui, float x0, float y, float x1) {
    using core::config::DataPlace;
    const float top = y;
    const core::config::DataFolder data = data_.Data();
    const std::string folder = core::platform::ToUtf8(data.folder);

    kit::RowSpec open;
    open.id = "settings.data.open";
    open.icon = "folder";
    open.label = Fill(text_, "launcher.settings.data.open");
    open.subtitle = folder;
    open.kind = kit::RowKind::Chevron;
    const char *where = data.fixed ? "launcher.settings.data.fixed"
                        : data.place == DataPlace::Portable ? "launcher.settings.data.portable"
                        : data.place == DataPlace::Custom   ? "launcher.settings.data.custom"
                                                            : "launcher.settings.data.user";
    open.captions.push_back({Fill(text_, where, {{"source", data.from}}), 0});
    const kit::Reply o = ui.ActionRow(open, x0, y, x1);
    if (o.activated) app_.OpenFolder(folder);
    y += o.h;

    // the move: beside the launcher, or back to the user's folder
    const bool portable = data.place != DataPlace::User;
    const bool can = !data.fixed && (portable || data_.CanBePortable());
    kit::RowSpec move;
    move.id = "settings.data.move";
    move.icon = portable ? "home" : "package";
    move.label = Fill(text_, portable ? "launcher.settings.data.to_user" : "launcher.settings.data.to_portable");
    move.captions.push_back({Fill(text_, portable ? "launcher.settings.data.to_user.caption" : "launcher.settings.data.to_portable.caption"), 0});
    if (!can && !data.fixed) move.captions.push_back({Fill(text_, "launcher.settings.data.read_only"), ui.theme.pal.warn});
    move.enabled = can;
    const kit::Reply m = ui.ActionRow(move, x0, y, x1);
    y += m.h;
    if (m.activated && can) {
        pending_place_ = portable ? DataPlace::User : DataPlace::Portable;
        kit::ModalSpec modal;
        modal.id = "settings.data.confirm";
        modal.title = move.label;
        modal.body = Fill(text_, "launcher.settings.data.confirm.body");
        kit::ModalAction go;
        go.label = Fill(text_, "launcher.settings.restart.confirm");
        go.kind = kit::ButtonKind::Primary;
        modal.actions = {go};
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
    }
    if (const auto r = ui.PollModal("settings.data.confirm"); r.state == kit::ModalResult::Action && r.index == 0) {
        std::string error;
        if (data_.MoveDataTo(pending_place_, &error)) {
            app_.RequestRestart();
        } else {
            kit::ToastSpec toast;
            toast.title = Fill(text_, "launcher.settings.data.failed");
            toast.body = error;
            toast.icon = "warning";
            toast.kind = kit::ToastKind::Error;
            ui.Toast(toast);
        }
    }

    // the library
    y += ui.Section(Fill(text_, "launcher.settings.library"), x0, y, x1);
    const std::string library = core::platform::ToUtf8(games_.LibraryFolder());
    kit::RowSpec lib;
    lib.id = "settings.library.open";
    lib.icon = "folder";
    lib.label = Fill(text_, "launcher.settings.library.open");
    lib.subtitle = library;
    lib.kind = kit::RowKind::Chevron;
    lib.captions.push_back({Fill(text_, "launcher.settings.library.caption"), 0});
    const kit::Reply l = ui.ActionRow(lib, x0, y, x1);
    if (l.activated) app_.OpenFolder(library);
    y += l.h;

    using Phase = core::games::LibraryMoveSnapshot::Phase;
    const core::games::LibraryMoveSnapshot s = games_.LibraryMove();
    kit::RowSpec mv;
    mv.id = "settings.library.move";
    mv.icon = "drive";
    mv.label = Fill(text_, "launcher.settings.library.move");
    mv.kind = kit::RowKind::Chevron;
    mv.enabled = s.phase != Phase::Moving;
    mv.busy = s.phase == Phase::Moving;
    if (s.phase == Phase::Moving) {
        const std::string name = games_.Catalog().Find(s.game) ? games_.Catalog().Find(s.game)->Name() : s.game;
        mv.captions.push_back({Fill(text_, "launcher.settings.library.moving",
                                    {{"game", name}, {"index", std::to_string(s.game_index)}, {"count", std::to_string(s.games)},
                                     {"percent", std::to_string(static_cast<int>(s.Progress() * 100))},
                                     {"done", Size(s.done)}, {"total", Size(s.total)}}),
                               ui.theme.pal.accent});
    } else if (s.phase == Phase::Failed) {
        mv.captions.push_back({Fill(text_, "launcher.settings.library.failed", {{"error", s.error}}), ui.theme.pal.warn});
    } else {
        mv.captions.push_back({Fill(text_, "launcher.settings.library.move.caption"), 0});
    }
    const kit::Reply mr = ui.ActionRow(mv, x0, y, x1);
    y += mr.h;
    if (mr.activated && s.phase != Phase::Moving) app_.PickFolder("settings.library", Fill(text_, "launcher.settings.library.pick"));
    if (const auto picked = app_.TakePicked("settings.library"); picked && !picked->empty()) {
        pending_library_ = *picked;
        uint64_t bytes = 0;
        const auto items = games_.LibraryMovePlan(core::platform::FromUtf8(pending_library_), &bytes);
        kit::ModalSpec modal;
        modal.id = "settings.library.confirm";
        modal.title = Fill(text_, "launcher.settings.library.move");
        modal.body = Fill(text_, items.empty() ? "launcher.settings.library.confirm.none" : "launcher.settings.library.confirm.body",
                          {{"count", std::to_string(items.size())}, {"size", Size(bytes)}, {"folder", pending_library_}});
        kit::ModalAction go;
        go.label = Fill(text_, "launcher.settings.library.confirm");
        go.kind = kit::ButtonKind::Primary;
        modal.actions = {go};
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
    }
    if (const auto r = ui.PollModal("settings.library.confirm"); r.state == kit::ModalResult::Action && r.index == 0) {
        std::string error;
        if (!games_.MoveLibrary(core::platform::FromUtf8(pending_library_), &error)) {
            kit::ToastSpec toast;
            toast.title = Fill(text_, "launcher.settings.library.refused");
            toast.body = Fill(text_, "launcher.settings.library.why." + error);
            toast.icon = "warning";
            toast.kind = kit::ToastKind::Warning;
            ui.Toast(toast);
        }
    }
    return y - top;
}

} // namespace infinity::ui