#include "core/games/GameLibrary.h"

#include <algorithm>
#include <system_error>
#include <utility>

#include "core/games/RecompSupport.h"
#include "core/log/Log.h"

#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

GameLibrary::GameLibrary(const IGameCatalog &catalog, ILibraryStore &store, fs::path recomplauncher_dir)
    : catalog_(catalog), store_(store), recomplauncher_dir_(std::move(recomplauncher_dir)) {
    UseLibraryRoot(store_.Folder());
}

bool GameLibrary::SetFolder(const fs::path &folder) {
    UseLibraryRoot(folder);
    return store_.SaveFolder(folder);
}

void GameLibrary::Refresh() {
    entries_ = store_.Load();
    apps_ = store_.Apps();
    gone_.clear();
    for (const LibraryEntry &e : entries_)
        if (e.gone) gone_.push_back(e);
    std::erase_if(entries_, [](const LibraryEntry &e) { return e.gone; });
    const std::vector<RecompLauncherEntry> rl = ReadRecompLauncherLibrary(recomplauncher_dir_);
    recomplauncher_paths_.clear();
    for (const RecompLauncherEntry &r : rl) recomplauncher_paths_.push_back(r.path);
    std::error_code ec;
    auto same = [&](const fs::path &a, const fs::path &b) { return a == b || fs::equivalent(a, b, ec); };
    // where Recomp Launcher says a folder's recomp is from (a folder without a recomplauncher.json of its own)
    auto repo_of = [&](const fs::path &install) {
        for (const RecompLauncherEntry &r : rl)
            if (same(r.path, install)) return r.repo;
        return std::string();
    };

    // Recomp Launcher's installs of the games Infinity knows: in the list on their own, once (one the player took off
    // Home stays off), to be set up for online play from their page
    bool adopted = false;
    for (const RecompLauncherEntry &r : rl) {
        const GameDescriptor *game = catalog_.FindByRepo(r.repo);
        if (!game || !fs::is_directory(r.path, ec)) continue;
        if (std::any_of(entries_.begin(), entries_.end(), [&](const LibraryEntry &e) { return e.game_id == game->Id(); })) continue;
        if (!InspectInstall(*game, r.path, {}, r.repo).installed) continue; // its program is not there
        LibraryEntry e;
        e.game_id = game->Id();
        e.install = r.path;
        e.origin = LibraryEntry::Origin::RecompLauncher;
        Recall(e);
        std::erase_if(gone_, [&](const LibraryEntry &g) { return g.game_id == e.game_id; });
        entries_.push_back(std::move(e));
        adopted_.push_back(game->Id());
        adopted = true;
        log::Info("library: {} from Recomp Launcher ({}, {})", game->Id(), r.repo, platform::ToUtf8(r.path));
    }
    if (adopted) Save();

    games_.clear();
    for (const LibraryEntry &e : entries_) {
        const GameDescriptor *game = catalog_.Find(e.game_id);
        if (!game || e.hidden) continue; // a game an older launcher supported, or one taken off Home: kept, not shown
        InstallFacts facts = InspectInstall(*game, e.install, e.paths, repo_of(e.install));
        if (facts.version.empty()) facts.version = RecordedVersion(e, game->infinity); // a recomp that does not say it
        if (!e.mod_held.empty() && facts.mod_installed) { // the version chosen, while the mod is still that one
            if (facts.mod_version.empty()) facts.mod_version = e.mod_held; // an old one that does not say it
            facts.mod_held = update::CompareVersions(facts.mod_version, e.mod_held) == 0;
        }
        LibraryEntry::TakenMod taken = e.Taken(game->infinity.App());
        facts.mod_taken_sha256 = std::move(taken.sha256), facts.mod_taken_version = std::move(taken.version);
        games_.push_back({e, std::move(facts)});
    }
    // a game keeps the app it is played with, whichever comes first in a later list
    bool learnt = false;
    for (const LibraryGame &g : games_)
        if (const std::string app = g.facts.game->infinity.App(); !app.empty() && !switched_)
            if (std::string &known = apps_[g.entry.game_id]; known.empty()) known = app, learnt = true;
    if (learnt) store_.SaveApps(apps_);
    // the catalog's order on Home, as Add a game lists them
    std::stable_sort(games_.begin(), games_.end(), [this](const LibraryGame &a, const LibraryGame &b) {
        auto index = [this](const std::string &id) {
            const auto &all = catalog_.All();
            return std::find_if(all.begin(), all.end(), [&](const GameDescriptor &g) { return g.Id() == id; }) - all.begin();
        };
        return index(a.entry.game_id) < index(b.entry.game_id);
    });

    // the others: a game the list has from another folder, or one the player took off Home (Add a game offers to use
    // this one)
    found_.clear();
    for (const RecompLauncherEntry &r : rl) {
        const GameDescriptor *game = catalog_.FindByRepo(r.repo);
        if (!game || !fs::is_directory(r.path, ec)) continue;
        const bool here =
            std::any_of(entries_.begin(), entries_.end(), [&](const LibraryEntry &e) { return !e.hidden && same(e.install, r.path); });
        const bool listed = std::any_of(found_.begin(), found_.end(), [&](const FoundInstall &f) { return f.game == game; });
        if (here || listed) continue;
        FoundInstall f{game, r, InspectInstall(*game, r.path, {}, r.repo)};
        f.taken_off = std::any_of(entries_.begin(), entries_.end(), [&](const LibraryEntry &e) { return e.hidden && e.game_id == game->Id(); });
        if (f.taken_off && !f.facts.installed) continue; // what an uninstall left (the saves kept): nothing to play
        found_.push_back(std::move(f));
    }
}

std::vector<std::string> GameLibrary::TakeAdopted() { return std::exchange(adopted_, {}); }
const LibraryGame *GameLibrary::Find(std::string_view game_id) const {
    for (const LibraryGame &g : games_)
        if (g.entry.game_id == game_id) return &g;
    return nullptr;
}

bool GameLibrary::Save() {
    std::vector<LibraryEntry> all = entries_;
    all.insert(all.end(), gone_.begin(), gone_.end());
    return store_.Save(all);
}

void GameLibrary::Recall(LibraryEntry &entry) const {
    if (!entry.mod_version.empty()) return;
    for (const auto *list : {&entries_, &gone_}) {
        const auto had = std::find_if(list->begin(), list->end(), [&](const LibraryEntry &e) { return e.game_id == entry.game_id && !e.mod_version.empty(); });
        if (had == list->end()) continue;
        entry.mod_version = had->mod_version, entry.mod_app = had->mod_app, entry.other_mods = had->other_mods;
        // the file itself was in that folder; another one says for itself what it has
        std::error_code ec;
        if (had->install == entry.install || fs::equivalent(had->install, entry.install, ec)) entry.mod_sha256 = had->mod_sha256;
        else for (auto &[app, mod] : entry.other_mods) mod.sha256.clear();
        return;
    }
}

bool GameLibrary::Add(LibraryEntry entry) {
    Recall(entry);
    for (auto *list : {&entries_, &gone_}) std::erase_if(*list, [&](const LibraryEntry &e) { return e.game_id == entry.game_id; });
    entries_.push_back(std::move(entry));
    const bool ok = Save();
    Refresh();
    return ok;
}

bool GameLibrary::Remove(std::string_view game_id) {
    // a Recomp Launcher install stays known, hidden: otherwise the next start would list it again
    for (LibraryEntry &e : entries_)
        if (e.game_id == game_id && e.origin == LibraryEntry::Origin::RecompLauncher) e.hidden = true;
    for (const LibraryEntry &e : entries_) {
        if (e.game_id != game_id || e.hidden || e.mod_version.empty()) continue;
        LibraryEntry kept;
        kept.gone = true, kept.game_id = e.game_id, kept.install = e.install, kept.mod_sha256 = e.mod_sha256, kept.mod_version = e.mod_version;
        kept.mod_app = e.mod_app, kept.other_mods = e.other_mods;
        std::erase_if(gone_, [&](const LibraryEntry &g) { return g.game_id == game_id; });
        gone_.push_back(std::move(kept));
    }
    std::erase_if(entries_, [&](const LibraryEntry &e) { return e.game_id == game_id && !e.hidden; });
    if (const auto app = apps_.find(game_id); app != apps_.end()) apps_.erase(app), store_.SaveApps(apps_); // added again, it starts anew
    const bool ok = Save();
    Refresh();
    return ok;
}

bool GameLibrary::Hide(std::string_view game_id) {
    for (LibraryEntry &e : entries_)
        if (e.game_id == game_id) e.hidden = true;
    const bool ok = Save();
    Refresh();
    return ok;
}

bool GameLibrary::PlayWith(std::string_view game_id, const std::string &app) {
    apps_[std::string(game_id)] = app, switched_ = true;
    return store_.SaveApps(apps_);
}

bool GameLibrary::FromRecompLauncher(const LibraryEntry &entry) const {
    if (entry.origin == LibraryEntry::Origin::RecompLauncher) return true;
    std::error_code ec;
    return std::any_of(recomplauncher_paths_.begin(), recomplauncher_paths_.end(),
                       [&](const fs::path &p) { return p == entry.install || fs::equivalent(p, entry.install, ec); });
}

bool GameLibrary::Update(const LibraryEntry &entry) {
    for (LibraryEntry &e : entries_)
        if (e.game_id == entry.game_id) e = entry;
    const bool ok = Save();
    Refresh();
    return ok;
}

namespace {
fs::path &ChosenRoot() {
    static fs::path root;
    return root;
}
} // namespace

fs::path GameLibrary::DefaultLibraryRoot() {
#if defined(_WIN32)
    fs::path drive = platform::EnvPath("SystemDrive");
    if (drive.empty()) drive = "C:";
    return fs::path(platform::ToUtf8(drive) + "\\") / "Infinity Library";
#else
    return platform::EnvPath("HOME") / "Games" / "Infinity Library";
#endif
}

fs::path GameLibrary::LibraryRoot() { return ChosenRoot().empty() ? DefaultLibraryRoot() : ChosenRoot(); }

void GameLibrary::UseLibraryRoot(const fs::path &folder) { ChosenRoot() = folder; }

fs::path GameLibrary::DefaultInstallDir(std::string_view game_id) { return LibraryRoot() / std::string(game_id); }

} // namespace infinity::core::games
