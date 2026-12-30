#include "core/games/GameLibrary.h"

#include <algorithm>
#include <system_error>
#include <utility>

#include "core/games/RecompSupport.h"
#include "core/platform/Candidate.h"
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
    apps_ = store_.Apps(), agreed_ = store_.Agreed();
    gone_.clear(), aside_.clear();
    for (const LibraryEntry &e : entries_)
        if (e.gone) gone_.push_back(e);
        else if (!e.aside.empty()) aside_.push_back(e);
    std::erase_if(entries_, [](const LibraryEntry &e) { return e.gone || !e.aside.empty(); });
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
        if (switched_.contains(e.game_id)) continue; // this folder is not what the game is described as
        InstallFacts facts = InspectInstall(*game, e.install, e.paths, repo_of(e.install));
        GiveFiles(facts, e.copy, e.inputs);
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
        if (const std::string app = g.facts.game->infinity.App(); !app.empty())
            if (std::string &known = apps_[g.entry.game_id]; known.empty()) known = app, learnt = true;
    if (learnt) store_.SaveApps(apps_);
    // and the recomp that is installed is known when that app is not there one day
    bool noted = false;
    for (LibraryGame &g : games_) {
        const InfinityProfile &profile = g.facts.game->infinity;
        const auto app = apps_.find(g.entry.game_id);
        if (profile.recomp.empty() || profile.recomp == g.entry.recomp || app == apps_.end() || app->second != profile.App()) continue;
        for (LibraryEntry &e : entries_)
            if (e.game_id == g.entry.game_id) e.recomp = g.entry.recomp = profile.recomp, noted = true;
    }
    if (noted) Save();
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
        const auto in = [](const std::vector<LibraryEntry> &list, const auto &is) { return std::any_of(list.begin(), list.end(), is); };
        const auto shown = [&](const LibraryEntry &e) { return !e.hidden && same(e.install, r.path); };
        const auto off = [&](const LibraryEntry &e) { return e.hidden && (e.aside.empty() ? e.game_id == game->Id() : same(e.install, r.path)); };
        const bool here = in(entries_, shown) || in(aside_, shown);
        const bool listed = std::any_of(found_.begin(), found_.end(), [&](const FoundInstall &f) { return f.game == game; });
        if (here || listed) continue;
        FoundInstall f{game, r, InspectInstall(*game, r.path, {}, r.repo)};
        f.taken_off = in(entries_, off) || in(aside_, off);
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
    all.insert(all.end(), aside_.begin(), aside_.end());
    all.insert(all.end(), gone_.begin(), gone_.end());
    return store_.Save(all);
}

void GameLibrary::Recall(LibraryEntry &entry) const {
    if (entry.mod_app.empty() && !entry.mod_version.empty()) return; // about whichever mod it has
    for (const auto *list : {&entries_, &aside_, &gone_}) {
        for (const LibraryEntry &had : *list) {
            if (had.game_id != entry.game_id || had.mod_version.empty()) continue;
            if (had.mod_app.empty() && !entry.recomp.empty() && !had.recomp.empty() && had.recomp != entry.recomp) continue; // some mod's, of another recomp
            // the file itself was in that folder; another one says for itself what it has
            std::error_code ec;
            const bool there = had.install == entry.install || fs::equivalent(had.install, entry.install, ec);
            const auto recall = [&](const std::string &app, LibraryEntry::TakenMod mod) {
                if (!there) mod.sha256.clear();
                if (entry.mod_version.empty()) entry.mod_app = app, entry.mod_sha256 = mod.sha256, entry.mod_version = mod.version;
                else if (!app.empty() && app != entry.mod_app) entry.other_mods.emplace(app, std::move(mod));
            };
            recall(had.mod_app, {had.mod_sha256, had.mod_version});
            if (entry.mod_app.empty()) return;
            for (const auto &[app, mod] : had.other_mods) recall(app, mod);
        }
    }
}

bool GameLibrary::Add(LibraryEntry entry) {
    if (const GameDescriptor *game = catalog_.Find(entry.game_id)) entry.recomp = game->infinity.recomp;
    Recall(entry);
    for (auto *list : {&entries_, &gone_}) std::erase_if(*list, [&](const LibraryEntry &e) { return e.game_id == entry.game_id; });
    std::erase_if(aside_, [&](const LibraryEntry &e) { return e.game_id == entry.game_id && e.install == entry.install; });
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
        kept.mod_app = e.mod_app, kept.other_mods = e.other_mods, kept.recomp = e.recomp;
        Recall(kept);
        std::erase_if(gone_, [&](const LibraryEntry &g) { return g.game_id == game_id; });
        gone_.push_back(std::move(kept));
    }
    std::erase_if(entries_, [&](const LibraryEntry &e) { return e.game_id == game_id && !e.hidden; });
    if (const GameDescriptor *game = catalog_.Find(game_id); game && game->infinity.own) switched_.emplace(game_id); // there is no such game any more
    BringBack(game_id);
    const bool ok = Save();
    Refresh();
    return ok;
}

// Its place on Home is for another install of the game, when there is one: played with the app it was. Without one, the game added
// again starts anew.
void GameLibrary::BringBack(std::string_view game_id) {
    const std::string id(game_id);
    const auto its = [&](const LibraryEntry &e) { return e.game_id == id; };
    auto back = std::find_if(aside_.rbegin(), aside_.rend(), [&](const LibraryEntry &e) { return its(e) && !e.hidden; }); // the last one there was
    const auto now = std::find_if(entries_.begin(), entries_.end(), its);
    if (back == aside_.rend() && now == entries_.end()) back = std::find_if(aside_.rbegin(), aside_.rend(), its); // one off Home stays known
    const bool shown = back != aside_.rend() && !back->hidden;
    std::string app = shown ? back->aside : std::string();
    if (back != aside_.rend()) {
        LibraryEntry entry = std::move(*back);
        aside_.erase(std::next(back).base());
        entry.aside.clear();
        if (now != entries_.end()) { // off Home, and Recomp Launcher's: known on
            const auto played = apps_.find(id);
            now->aside = played == apps_.end() || played->second.empty() ? app : played->second;
            aside_.push_back(std::move(*now));
            entries_.erase(now);
        }
        entries_.push_back(std::move(entry));
    }
    if (shown) PlayWith(id, app);
    else if (apps_.erase(id)) store_.SaveApps(apps_);
}

bool GameLibrary::Hide(std::string_view game_id) {
    for (LibraryEntry &e : entries_)
        if (e.game_id == game_id) e.hidden = true;
    if (std::any_of(aside_.begin(), aside_.end(), [&](const LibraryEntry &e) { return e.game_id == game_id && !e.hidden; })) BringBack(game_id);
    const bool ok = Save();
    Refresh();
    return ok;
}

bool GameLibrary::PlayWith(std::string_view game_id, const std::string &app) {
    const std::string id(game_id);
    apps_[id] = app;
    const GameDescriptor *now = catalog_.Find(id);
    if (now && now->infinity.App() == app) switched_.erase(id);
    else switched_.insert(id);
    return store_.SaveApps(apps_);
}

bool GameLibrary::Agreed(std::string_view app, std::string_view developer) const {
    const auto it = agreed_.find(app);
    return it != agreed_.end() && it->second == developer;
}

bool GameLibrary::Agree(const std::string &app, const std::string &developer) {
    AgreedApps now = agreed_;
    now[app] = developer;
    if (!store_.SaveAgreed(now)) return false;
    agreed_ = std::move(now);
    return true;
}

bool GameLibrary::Exchange(LibraryEntry next, const std::string &app, const std::string &now_app, bool keep) {
    const std::string id = next.game_id;
    next.aside.clear();
    Recall(next);
    std::error_code ec;
    std::erase_if(aside_, [&](const LibraryEntry &e) { return e.game_id == id && (e.install == next.install || fs::equivalent(e.install, next.install, ec)); });
    for (LibraryEntry &e : entries_) {
        if (e.game_id != id || !keep) continue;
        e.aside = now_app;
        aside_.push_back(e);
    }
    std::erase_if(entries_, [&](const LibraryEntry &e) { return e.game_id == id; });
    entries_.push_back(std::move(next));
    const bool ok = Save() && PlayWith(id, app);
    Refresh();
    return ok;
}

bool GameLibrary::UpdateAside(const fs::path &install, const LibraryEntry &entry) {
    for (LibraryEntry &e : aside_)
        if (e.install == install) e = entry;
    const bool ok = Save();
    Refresh();
    return ok;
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
    const char *own = platform::Candidate() ? "Infinity Library Preview" : "Infinity Library";
#if defined(_WIN32)
    fs::path drive = platform::EnvPath("SystemDrive");
    if (drive.empty()) drive = "C:";
    return fs::path(platform::ToUtf8(drive) + "\\") / own;
#else
    return platform::EnvPath("HOME") / "Games" / own;
#endif
}

fs::path GameLibrary::LibraryRoot() { return ChosenRoot().empty() ? DefaultLibraryRoot() : ChosenRoot(); }

void GameLibrary::UseLibraryRoot(const fs::path &folder) { ChosenRoot() = folder; }

fs::path GameLibrary::DefaultInstallDir(std::string_view game_id) { return LibraryRoot() / std::string(game_id); }

fs::path GameLibrary::NewInstallDir(const GameDescriptor &game, bool beside) const {
    const std::string name = game.infinity.folder.empty() ? game.Id() : game.infinity.folder;
    std::error_code ec;
    for (int n = 1;; ++n) {
        const fs::path dir = DefaultInstallDir(n == 1 ? name : name + "-" + std::to_string(n));
        const auto has = [&](const LibraryEntry &e) { return (beside || !e.aside.empty() || e.game_id != game.Id()) && (e.install == dir || fs::equivalent(e.install, dir, ec)); };
        if (std::none_of(entries_.begin(), entries_.end(), has) && std::none_of(aside_.begin(), aside_.end(), has)) return dir;
    }
}

} // namespace infinity::core::games
