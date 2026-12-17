#include "ui/pages/ModsPage.h"

#include <algorithm>
#include <format>
#include <system_error>

#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace fs = std::filesystem;
using core::mods::InstalledMod;
using core::mods::ModJobSnapshot;

namespace {

constexpr const char *kPicker = "mods.zip";
constexpr const char *kDetail = "mods.detail";

// The game is playing or being set up: its mods stay as they are until it ends.
bool Busy(const core::games::IGameService &games, const std::string &id) {
    const auto play = games.Playing();
    const bool playing = play.game_id == id && (play.phase == core::games::PlaySnapshot::Phase::Preparing ||
                                                play.phase == core::games::PlaySnapshot::Phase::Running);
    const bool setting_up = games.SetupGame() == id && games.Setup().phase == core::games::SetupSnapshot::Phase::Running;
    return playing || setting_up;
}

std::string FileUrl(const fs::path &folder) {
    std::string p = core::platform::ToUtf8(folder);
    std::replace(p.begin(), p.end(), '\\', '/');
    return p.starts_with('/') ? "file://" + p : "file:///" + p;
}

// "340 KB", "12.5 MB"
std::string SizeText(uint64_t bytes) {
    if (bytes < 1024 * 1024) return std::format("{} KB", (bytes + 1023) / 1024);
    if (bytes < 1024ull * 1024 * 1024) return std::format("{:.1f} MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    return BytesText(bytes);
}

// One of an archive's mods as the player reads it: its folder's name ("Perf/Strong/" is "Strong").
std::string VariantName(std::string v) {
    while (!v.empty() && v.back() == '/') v.pop_back();
    const size_t slash = v.rfind('/');
    return slash == std::string::npos ? v : v.substr(slash + 1);
}

std::string Joined(const std::vector<std::string> &parts, std::string_view between) {
    std::string out;
    for (const std::string &p : parts) {
        if (p.empty()) continue;
        if (!out.empty()) out += between;
        out += p;
    }
    return out;
}

} // namespace

ModsPage::ModsPage(IAppControl &app, core::games::IGameService &games, core::mods::IModManager &mods, core::mods::IModSource &source,
                   IRemotePictures &pictures, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : app_(app), games_(games), mods_(mods), selection_(selection), text_(text), get_(source, mods, pictures, app, text) {}

void ModsPage::OnEnter() {
    if (selection_.game_id != game_id_) category_ = 0, open_.clear(), game_id_ = selection_.game_id;
    if (selection_.tab == "get") category_ = 1, selection_.tab.clear(); // opened on Get mods (a screenshot)
    error_.clear();
    games_.Refresh();
    Look();
}

void ModsPage::Look() {
    game_.reset();
    list_.clear();
    const core::games::LibraryGame *g = games_.Find(game_id_);
    if (!g || !g->facts.game) return;
    game_name_ = g->facts.game->Name();
    game_ = mods_.For(g->facts);
    if (!game_) return;
    list_ = game_->store->List();
    get_.Show(game_->gamebanana, game_name_);
    if (!open_.empty() && std::none_of(list_.begin(), list_.end(), [&](const InstalledMod &m) { return m.folder == open_; })) open_.clear();
}

bool ModsPage::OnBack() {
    if (category_ == 1 && get_.Back()) return true;
    if (!open_.empty()) {
        open_.clear();
        return true;
    }
    return false;
}

void ModsPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    const auto &pal = ui.theme.pal;
    if (const auto picked = app_.TakePicked(kPicker); picked && !picked->empty()) InstallPicked(*picked);
    ui.PageHeader("package", Fill(text_, "mods.title", {{"game", game_name_}}));
    const float top = m.header, bottom = ui.H() - m.hint_bar;
    std::vector<kit::Hint> hints;
    if (!game_) { // not installed, or a recomp that loads no mods
        ui.Note(Fill(text_, "mods.none"), 160, top + 30, ui.W() - 160, pal.warn);
        ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}});
        return;
    }
    const bool busy = Busy(games_, game_id_);

    std::vector<kit::SidebarItem> items;
    kit::SidebarItem installed;
    installed.key = "installed", installed.title = Fill(text_, "mods.installed"), installed.icon = "package";
    items.push_back(installed);
    if (game_->gamebanana > 0) {
        kit::SidebarItem site;
        site.key = "get", site.title = Fill(text_, "mods.get"), site.icon = "download";
        items.push_back(site);
    }
    const int count = static_cast<int>(items.size());
    category_ = std::clamp(category_, 0, count - 1);
    const bool drawer = !open_.empty() || get_.DrawerOpen();
    const int picked = ui.Sidebar("mods.side", items, category_, kit::Rect{m.margin, top, m.margin + m.sidebar, bottom});
    if (picked >= 0) category_ = picked;
    if (!drawer && count > 1 && (ui.Pressed(kit::Pad::LB) || ui.Pressed(kit::Pad::RB))) category_ = 1 - category_;
    if (category_ != 0) open_.clear(); // an installed mod's details belong to their list

    const kit::Rect pane{m.margin + m.sidebar + 1.5f + 62, top, ui.W() - m.margin - 60, bottom};
    if (category_ == 0) Installed(ui, pane, busy, hints);
    else get_.Frame(ui, *game_, pane, busy || mods_.Job().Busy(), hints);
    if (category_ == 0) Details(ui, busy);

    if (count > 1 && !drawer) hints.insert(hints.begin(), {{kit::Pad::LB, ""}, {kit::Pad::RB, Fill(text_, "mods.categories")}});
    hints.push_back({kit::Pad::Back, Fill(text_, drawer ? "hint.close" : "hint.back")});
    ui.HintBar(hints);

    if (const auto r = ui.PollModal("mods.remove.modal"); r.state == kit::ModalResult::Action && r.index == 0 && !open_.empty() && !busy) {
        std::string error;
        const auto it = std::find_if(list_.begin(), list_.end(), [&](const InstalledMod &mod) { return mod.folder == open_; });
        const std::string name = it != list_.end() ? it->name : open_;
        if (game_->store->Remove(open_, &error)) {
            kit::ToastSpec toast;
            toast.title = Fill(text_, "mods.removed", {{"name", name}});
            toast.icon = "trash";
            ui.Toast(toast);
            open_.clear();
            error_.clear();
        } else {
            error_ = Fill(text_, "mods.error.remove", {{"detail", error}});
        }
        Look();
    }
    Job(ui);
}

float ModsPage::Installed(kit::Ui &ui, const kit::Rect &pane, bool busy, std::vector<kit::Hint> &hints) {
    const auto &pal = ui.theme.pal;
    const float x0 = pane.x0, x1 = pane.x1;
    const bool job = mods_.Job().Busy();
    const core::mods::IModStore &store = *game_->store;
    ui.BeginGroup("mods.pane");
    const float off = ui.BeginScroll("mods.installed", kit::Rect{x0 - 40, pane.y0, x1 + 40, pane.y1});
    float y = pane.y0 - off;
    y += ui.Section(Fill(text_, "mods.installed"), x0, y, x1, 30) + 8;
    y += ui.Note(Fill(text_, store.CanSwitch() ? "mods.caption" : "mods.caption.all", {{"game", game_name_}}), x0, y + 10, x1) + 30;
    if (busy) y += ui.Note(Fill(text_, "mods.busy"), x0, y, x1, pal.warn) + 20;
    if (!error_.empty()) y += ui.Note(error_, x0, y, x1, pal.bad) + 20;

    const std::vector<std::string> formats = game_->installer->Formats();
    kit::RowSpec zip;
    zip.id = "mods.install_zip";
    zip.icon = "plus";
    zip.label = Fill(text_, "mods.install_zip");
    zip.kind = kit::RowKind::Chevron;
    zip.enabled = !busy && !job;
    std::vector<std::string> upper;
    for (const std::string &f : formats) {
        std::string u = f;
        std::transform(u.begin(), u.end(), u.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        upper.push_back("." + u);
    }
    zip.subtitle = Fill(text_, "mods.install_zip.caption", {{"formats", Joined(upper, ", ")}});
    kit::Reply r = ui.ActionRow(zip, x0 - 20, y, x1 + 20);
    if (r.activated && zip.enabled) app_.PickFile(kPicker, Fill(text_, "mods.install_zip.pick", {{"game", game_name_}}), Joined(formats, ";"));
    y += r.h + 8;
    kit::RowSpec folder;
    folder.id = "mods.open_folder";
    folder.icon = "folder";
    folder.label = Fill(text_, "mods.open_folder");
    folder.kind = kit::RowKind::Chevron;
    folder.subtitle = core::platform::ToUtf8(store.Folder());
    r = ui.ActionRow(folder, x0 - 20, y, x1 + 20);
    if (r.activated) {
        std::error_code ec;
        fs::create_directories(store.Folder(), ec);
        app_.OpenUrl(FileUrl(store.Folder()));
    }
    y += r.h + 8;

    y += ui.Section(Fill(text_, "mods.list", {{"count", std::to_string(list_.size())}}), x0, y, x1) + 8;
    if (list_.empty()) y += ui.Note(Fill(text_, "mods.empty"), x0, y + 10, x1) + 20;
    const InstalledMod *focused = nullptr;
    for (const InstalledMod &mod : list_) {
        kit::RowSpec row;
        row.id = "mods.mod." + mod.folder;
        row.icon = mod.ours ? "globe" : "package";
        row.label = mod.name;
        std::vector<std::string> about = {mod.version.empty() ? "" : "v" + mod.version, mod.author};
        if (mod.origin) about.push_back(Fill(text_, "mods.from_gamebanana"));
        row.subtitle = Joined(about, " · ");
        if (mod.ours) {
            row.kind = kit::RowKind::Value;
            row.value = Fill(text_, "mods.always_on");
        } else if (store.CanSwitch()) {
            row.kind = kit::RowKind::Toggle;
            row.on = mod.enabled;
        } else {
            row.kind = kit::RowKind::Chevron;
        }
        const kit::Reply mr = ui.Row(row, x0 - 20, y, x1 + 20);
        if (mr.activated && open_.empty()) open_ = mod.folder;
        if (mr.focused) focused = &mod;
        y += mr.h + 8;
    }
    ui.EndScroll(y + off - pane.y0 + 40);
    ui.EndGroup();

    const bool switchable = focused && !focused->ours && store.CanSwitch() && !busy && open_.empty();
    if (switchable) {
        hints.push_back({kit::Pad::X, Fill(text_, focused->enabled ? "mods.hint.off" : "mods.hint.on")});
        if (ui.Pressed(kit::Pad::X)) Switch(*focused, !focused->enabled);
    }
    if (open_.empty()) hints.push_back({kit::Pad::Accept, Fill(text_, "hint.select")});
    return y;
}

void ModsPage::Switch(const InstalledMod &mod, bool on) {
    std::string error;
    const std::string folder = mod.folder; // the list is read again below
    if (!game_->store->SetEnabled(folder, on, &error)) error_ = Fill(text_, "mods.error.switch", {{"detail", error}});
    else error_.clear();
    Look();
}

// An installed mod's details, in a drawer: switched on or off, removed, its page on the site.
void ModsPage::Details(kit::Ui &ui, bool busy) {
    if (open_.empty()) return;
    if (ui.LayerDismissed(kDetail)) {
        open_.clear();
        return;
    }
    const auto it = std::find_if(list_.begin(), list_.end(), [&](const InstalledMod &mod) { return mod.folder == open_; });
    if (it == list_.end()) {
        open_.clear();
        return;
    }
    const InstalledMod mod = *it; // a copy: switching it reads the list again
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    kit::DrawerSpec d;
    d.id = kDetail;
    d.icon = mod.ours ? "globe" : "package";
    d.title = mod.name;
    d.subtitle = mod.version.empty() ? "" : "v" + mod.version;
    d.width = 900;
    d.bottom = ui.H() - ui.theme.m.hint_bar;
    const kit::Rect area = ui.BeginDrawer(d);
    const float pad = 36, x0 = area.x0 + pad, x1 = area.x1 - pad, top = area.y0 + ui.theme.m.header + 16;
    ui.BeginGroup("mods.detail.group");
    const float off = ui.BeginScroll("mods.detail.scroll", kit::Rect{x0 - 16, top, x1 + 16, area.y1 - pad});
    float y = top - off;
    if (!mod.author.empty()) y += ui.Note(Fill(text_, "mods.detail.author", {{"author", mod.author}}), x0, y, x1) + 6;
    y += ui.Note(Fill(text_, "mods.detail.folder", {{"folder", mod.folder}}), x0, y, x1) + 6;
    if (!mod.parts.empty()) y += ui.Note(Fill(text_, "mods.detail.parts", {{"parts", Joined(mod.parts, ", ")}}), x0, y, x1) + 6;
    y += 14;
    if (mod.ours) {
        y += ui.Note(Fill(text_, "mods.detail.ours"), x0, y, x1, pal.accent) + 20;
    } else if (game_->store->CanSwitch()) {
        kit::RowSpec on;
        on.id = "mods.detail.enabled";
        on.label = Fill(text_, "mods.detail.enabled");
        on.enabled = !busy;
        bool value = mod.enabled;
        const kit::Reply r = ui.ToggleRow(on, &value, x0 - 12, y, x1 + 12);
        if (r.changed && on.enabled) Switch(mod, value);
        y += r.h + 16;
    }
    if (!mod.description.empty())
        y += ui.TextWrap(kit::Weight::Regular, type.body, x0, y, pal.text, mod.description, x1 - x0, type.body_line) + 24;
    if (mod.origin && !mod.origin->url.empty()) {
        kit::RowSpec site;
        site.id = "mods.detail.site";
        site.icon = "globe";
        site.label = Fill(text_, "mods.open_site");
        site.kind = kit::RowKind::Chevron;
        const kit::Reply r = ui.ActionRow(site, x0 - 12, y, x1 + 12);
        if (r.activated) app_.OpenUrl(mod.origin->url);
        y += r.h + 8;
    }
    if (!mod.ours) {
        kit::RowSpec remove;
        remove.id = "mods.detail.remove";
        remove.icon = "trash";
        remove.label = Fill(text_, "mods.remove");
        remove.destructive = true;
        remove.enabled = !busy;
        const kit::Reply r = ui.ActionRow(remove, x0 - 12, y, x1 + 12);
        if (r.activated && remove.enabled) {
            kit::ModalSpec modal;
            modal.id = "mods.remove.modal";
            modal.title = Fill(text_, "mods.remove.title", {{"name", mod.name}});
            modal.body = Fill(text_, "mods.remove.body", {{"folder", mod.folder}});
            kit::ModalAction yes;
            yes.label = Fill(text_, "mods.remove.confirm");
            yes.kind = kit::ButtonKind::Danger;
            modal.actions = {yes};
            modal.bottom = Fill(text_, "common.cancel");
            ui.OpenModal(modal);
        }
        y += r.h + 8;
    }
    ui.EndScroll(y + off - top + 20);
    ui.EndGroup();
    ui.EndDrawer();
}

void ModsPage::InstallPicked(const std::string &path) {
    if (!game_ || Busy(games_, game_id_)) return;
    core::mods::ModJobRequest request;
    request.archive = core::platform::FromUtf8(path);
    request.label = core::platform::ToUtf8(request.archive.filename());
    request.installer = game_->installer;
    request.store = game_->store;
    answered_ = false;
    mods_.Install(std::move(request));
}

void ModsPage::Job(kit::Ui &ui) {
    const ModJobSnapshot snap = mods_.Job();
    if (snap.Busy()) {
        answered_ = false;
        kit::ModalSpec modal;
        modal.id = "mods.job";
        modal.title = Fill(text_, "mods.job.title", {{"name", snap.label}});
        if (snap.phase == ModJobSnapshot::Phase::Downloading)
            modal.body = snap.total ? Fill(text_, "mods.job.downloading", {{"done", SizeText(snap.received)}, {"total", SizeText(snap.total)}})
                                    : Fill(text_, "mods.job.connecting");
        else
            modal.body = Fill(text_, "mods.job.installing", {{"percent", std::to_string(static_cast<int>(snap.progress * 100))}});
        modal.busy = true;
        modal.dismissable = false;
        kit::ModalAction cancel;
        cancel.label = Fill(text_, "common.cancel");
        modal.actions = {cancel};
        ui.OpenModal(modal);
        if (const auto r = ui.PollModal("mods.job"); r.state == kit::ModalResult::Action) mods_.Cancel();
        return;
    }
    if (ui.ModalOpen("mods.job")) ui.CloseModal("mods.job");
    ui.PollModal("mods.job");

    // the questions an install asked: answered, it is tried again
    if (const auto r = ui.PollModal("mods.variants"); r.state == kit::ModalResult::Choice && r.index >= 0 &&
                                                       r.index < static_cast<int>(variants_.size())) {
        if (auto retry = mods_.LastJob()) {
            retry->options.variant = variants_[static_cast<size_t>(r.index)];
            if (!retry->options.name.empty()) retry->options.name += " - " + VariantName(retry->options.variant);
            answered_ = false;
            mods_.Install(std::move(*retry));
        }
        return;
    } else if (r.state == kit::ModalResult::Dismissed) {
        mods_.Clear();
    }
    if (const auto r = ui.PollModal("mods.exists"); r.state == kit::ModalResult::Action && r.index == 0) {
        if (auto retry = mods_.LastJob()) {
            retry->options.replace = true;
            answered_ = false;
            mods_.Install(std::move(*retry));
        }
        return;
    } else if (r.state == kit::ModalResult::Dismissed) {
        mods_.Clear();
    }
    if (answered_ || (snap.phase != ModJobSnapshot::Phase::Done && snap.phase != ModJobSnapshot::Phase::Failed)) return;
    answered_ = true;
    if (snap.phase == ModJobSnapshot::Phase::Done) {
        kit::ToastSpec toast;
        toast.title = Fill(text_, "mods.installed.toast", {{"name", snap.outcome.folder}});
        toast.body = Fill(text_, game_ && game_->store->CanSwitch() ? "mods.installed.on" : "mods.installed.body");
        toast.icon = "check";
        toast.kind = kit::ToastKind::Success;
        ui.Toast(toast);
        mods_.Clear();
        category_ = 0;
        Look();
        return;
    }
    Failed(ui, snap.outcome);
}

void ModsPage::Failed(kit::Ui &ui, const core::mods::InstallOutcome &outcome) {
    const std::string name = mods_.Job().label;
    if (outcome.error == "variants" && !outcome.variants.empty()) {
        variants_ = outcome.variants;
        kit::ModalSpec modal;
        modal.id = "mods.variants";
        modal.title = Fill(text_, "mods.variants.title", {{"name", name}});
        modal.body = Fill(text_, "mods.variants.body");
        for (const std::string &v : variants_) {
            kit::ModalChoice choice;
            choice.label = VariantName(v);
            if (choice.label != v && v.find('/') != std::string::npos) choice.caption = v;
            modal.choices.push_back(std::move(choice));
        }
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
        return;
    }
    if (outcome.error == "exists") {
        kit::ModalSpec modal;
        modal.id = "mods.exists";
        modal.title = Fill(text_, "mods.exists.title", {{"name", name}});
        modal.body = Fill(text_, "mods.exists.body");
        kit::ModalAction replace;
        replace.label = Fill(text_, "mods.exists.replace");
        replace.kind = kit::ButtonKind::Danger;
        modal.actions = {replace};
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
        return;
    }
    mods_.Clear();
    if (outcome.error == "cancelled") {
        kit::ToastSpec toast;
        toast.title = Fill(text_, "mods.job.cancelled", {{"name", name}});
        toast.icon = "info";
        ui.Toast(toast);
        return;
    }
    static constexpr std::string_view kKnown[] = {"not-a-zip", "not-a-mod", "unsafe", "too-big", "ours", "unpack", "importer",
                                                  "network", "size", "checksum"};
    const bool known = std::find(std::begin(kKnown), std::end(kKnown), outcome.error) != std::end(kKnown);
    kit::ModalSpec modal;
    modal.id = "mods.error";
    modal.title = Fill(text_, "mods.error.title", {{"name", name}});
    modal.body = Fill(text_, "mods.error." + (known ? outcome.error : std::string("other")), {{"detail", outcome.detail}, {"game", game_name_}});
    if (!outcome.detail.empty() && known && outcome.error != "importer") modal.paras.push_back({outcome.detail, kit::ModalPara::Muted});
    modal.bottom = Fill(text_, "hint.close");
    ui.OpenModal(modal);
}

} // namespace infinity::ui
