#include "ui/pages/GameFoldersPage.h"

#include <system_error>
#include <vector>

#include "core/games/PlayerFiles.h"
#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace fs = std::filesystem;
using core::games::LibraryGame;
using core::games::RecompPaths;

namespace {

struct PartView {
    const char *name; // its row's id, its texts' keys and its picker's id
    const char *icon;
};
constexpr PartView kViews[] = {{.name = "program", .icon = "program"}, {.name = "mods", .icon = "package"}, {.name = "data", .icon = "folder"}};

// One part of the paths, by its index in kViews.
template <class Paths>
auto &Of(Paths &paths, int part) {
    return part == 0 ? paths.program : part == 1 ? paths.mods : paths.data;
}

std::string PickerId(int part) { return std::string("gamefolders.") + kViews[part].name; }

// The game is playing or being set up: its parts stay where they are until it ends.
bool Busy(const core::games::IGameService &games, const std::string &id) {
    const auto play = games.Playing();
    const bool playing = play.game_id == id && (play.phase == core::games::PlaySnapshot::Phase::Preparing ||
                                                play.phase == core::games::PlaySnapshot::Phase::Running);
    const bool setting_up = games.SetupGame() == id && games.Setup().phase == core::games::SetupSnapshot::Phase::Running;
    return playing || setting_up;
}

} // namespace

GameFoldersPage::GameFoldersPage(IAppControl &app, core::games::IGameService &games, GameSelection &selection,
                                 const core::i18n::ITextCatalog &text)
    : app_(app), games_(games), selection_(selection), text_(text) {}

void GameFoldersPage::OnEnter() {
    error_.clear();
    change_.reset();
    games_.Refresh();
    Look();
}

void GameFoldersPage::Look() {
    defaults_ = {};
    missing_ = {};
    const LibraryGame *g = games_.Find(selection_.game_id);
    if (!g || !g->facts.game) return;
    for (int part = 0; part < kParts; ++part) {
        core::games::InstallFacts own = g->facts;
        Of(own.paths, part).clear(); // the others stay: the mods folder's default is under the data the player picked
        core::games::FindData(own);
        const fs::path path = part == kProgram ? own.Program() : part == kMods ? own.ModsDir() : own.Places().Data();
        defaults_[static_cast<size_t>(part)] = core::platform::ToUtf8(path);
        std::error_code ec;
        const fs::path &set = Of(g->entry.paths, part);
        missing_[static_cast<size_t>(part)] = !set.empty() && !fs::exists(set, ec);
    }
}

void GameFoldersPage::Pick(const std::string &game, Part part) {
    const std::string title = Fill(text_, std::string("game.folders.pick.") + kViews[part].name, {{"game", game}});
    if (part != kProgram) {
        app_.PickFolder(PickerId(part), title);
        return;
    }
#if defined(_WIN32)
    app_.PickFile(PickerId(part), title, "exe");
#else
    app_.PickFile(PickerId(part), title, ""); // an AppImage, a binary: no extension says which
#endif
}

void GameFoldersPage::Change(Part part, const fs::path &path) {
    const LibraryGame *g = games_.Find(selection_.game_id);
    if (!g) return;
    RecompPaths paths = g->entry.paths;
    if (part == kParts) paths = {};
    else Of(paths, part) = path;
    std::string error;
    error_.clear();
    if (!games_.SetPaths(selection_.game_id, paths, &error)) {
        const bool known = error == "not-a-file" || error == "not-a-folder";
        error_ = Fill(text_, "game.folders.error." + (known ? error : std::string("other")), {{"detail", error}});
    }
    Look();
}

void GameFoldersPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    const auto &pal = ui.theme.pal;
    for (int part = 0; part < kParts; ++part)
        if (const auto picked = app_.TakePicked(PickerId(part)); picked && !picked->empty())
            change_.emplace(static_cast<Part>(part), core::platform::FromUtf8(*picked));

    const LibraryGame *g = games_.Find(selection_.game_id);
    const std::string name = g && g->facts.game ? g->facts.game->Name() : std::string();
    ui.PageHeader("folder", Fill(text_, "game.folders.title", {{"game", name}}));
    std::vector<kit::Hint> hints = {{kit::Pad::Back, Fill(text_, "hint.back")}};
    if (!g || !g->facts.game) {
        ui.HintBar(hints);
        return;
    }
    const bool busy = Busy(games_, selection_.game_id);
    const float x0 = 160, x1 = ui.W() - 160, top = m.header, bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("gamefolders.list", kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top + 10 - off;
    y += ui.Note(Fill(text_, "game.folders.caption"), x0, y + 20, x1) + 30;
    if (busy) y += ui.Note(Fill(text_, "game.folders.busy"), x0, y, x1, pal.warn) + 20;
    if (!error_.empty()) y += ui.Note(error_, x0, y, x1, pal.bad) + 20;

    int focused_own = -1; // the focused row, when it is set to a place of the player's (X puts it back)
    for (int part = 0; part < kParts; ++part) {
        if (part == kData && !g->facts.game->UsesData()) continue; // it keeps nothing there
        const fs::path &own = Of(g->entry.paths, part);
        kit::RowSpec row;
        row.id = PickerId(part);
        row.icon = kViews[part].icon;
        row.label = Fill(text_, std::string("game.folders.") + kViews[part].name);
        row.kind = kit::RowKind::Chevron;
        row.enabled = !busy;
        row.dot = !own.empty();
        row.subtitle = own.empty() ? Fill(text_, "game.folders.default", {{"path", defaults_[static_cast<size_t>(part)]}})
                                   : core::platform::ToUtf8(own);
        if (missing_[static_cast<size_t>(part)]) row.captions.push_back({.text = Fill(text_, "game.folders.missing"), .colour = pal.warn});
        const kit::Reply r = ui.ActionRow(row, x0 - 20, y, x1 + 20);
        if (r.activated && row.enabled) Pick(name, static_cast<Part>(part));
        if (r.focused && row.dot && row.enabled) focused_own = part;
        y += r.h + 8;
    }
    kit::RowSpec reset;
    reset.id = "gamefolders.reset";
    reset.icon = "refresh";
    reset.label = Fill(text_, "game.folders.reset");
    reset.enabled = !busy && g->entry.paths != RecompPaths{};
    y += 20;
    const kit::Reply r = ui.ActionRow(reset, x0 - 20, y, x1 + 20);
    if (r.activated && reset.enabled) change_.emplace(kParts, fs::path());
    y += r.h;
    ui.EndScroll(y + off - top + 40);

    if (focused_own >= 0) {
        hints.push_back({kit::Pad::X, Fill(text_, "game.folders.hint.default")});
        if (ui.Pressed(kit::Pad::X)) change_.emplace(static_cast<Part>(focused_own), fs::path());
    }
    hints.push_back({kit::Pad::Accept, Fill(text_, "hint.select")});
    ui.HintBar(hints);
    // last: the change reads the folders again, and the game drawn above is not the same one after it
    if (change_ && !busy) Change(change_->first, change_->second);
    change_.reset();
}

} // namespace infinity::ui
