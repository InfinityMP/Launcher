#include "core/games/GameLibrary.h"

#include <algorithm>
#include <system_error>

#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

GameLibrary::GameLibrary(const IGameCatalog &catalog, ILibraryStore &store, fs::path recomplauncher_dir)
    : catalog_(catalog), store_(store), recomplauncher_dir_(std::move(recomplauncher_dir)) {}

void GameLibrary::Refresh() {
    entries_ = store_.Load();
    games_.clear();
    for (const LibraryEntry &e : entries_) {
        const GameDescriptor *game = catalog_.Find(e.game_id);
        if (!game || e.hidden) continue; // a game an older launcher supported, or one taken off Home: kept, not shown
        games_.push_back({e, InspectInstall(*game, e.install, e.paths)});
    }
    // the catalog's order on Home, as Add a game lists them
    std::stable_sort(games_.begin(), games_.end(), [this](const LibraryGame &a, const LibraryGame &b) {
        auto index = [this](const std::string &id) {
            const auto &all = catalog_.All();
            return std::find_if(all.begin(), all.end(), [&](const GameDescriptor &g) { return g.Id() == id; }) - all.begin();
        };
        return index(a.entry.game_id) < index(b.entry.game_id);
    });

    found_.clear();
    std::error_code ec;
    for (const RecompLauncherEntry &rl : ReadRecompLauncherLibrary(recomplauncher_dir_)) {
        const GameDescriptor *game = catalog_.FindByRepo(rl.repo);
        const bool known = std::any_of(entries_.begin(), entries_.end(), [&](const LibraryEntry &e) { return game && e.game_id == game->Id(); });
        if (!game || known || !fs::is_directory(rl.path, ec)) continue;
        const bool listed = std::any_of(found_.begin(), found_.end(), [&](const FoundInstall &f) { return f.game == game; });
        if (listed) continue;
        found_.push_back({game, rl, InspectInstall(*game, rl.path)});
    }
}

const LibraryGame *GameLibrary::Find(std::string_view game_id) const {
    for (const LibraryGame &g : games_)
        if (g.entry.game_id == game_id) return &g;
    return nullptr;
}

bool GameLibrary::Add(LibraryEntry entry) {
    std::erase_if(entries_, [&](const LibraryEntry &e) { return e.game_id == entry.game_id; });
    entries_.push_back(std::move(entry));
    const bool ok = store_.Save(entries_);
    Refresh();
    return ok;
}

bool GameLibrary::Remove(std::string_view game_id) {
    // a Recomp Launcher install stays known, hidden: otherwise the next start would list it again
    for (LibraryEntry &e : entries_)
        if (e.game_id == game_id && e.origin == LibraryEntry::Origin::RecompLauncher) e.hidden = true;
    std::erase_if(entries_, [&](const LibraryEntry &e) { return e.game_id == game_id && !e.hidden; });
    const bool ok = store_.Save(entries_);
    Refresh();
    return ok;
}

bool GameLibrary::Update(const LibraryEntry &entry) {
    for (LibraryEntry &e : entries_)
        if (e.game_id == entry.game_id) e = entry;
    const bool ok = store_.Save(entries_);
    Refresh();
    return ok;
}

fs::path GameLibrary::DefaultInstallDir(std::string_view game_id) {
#if defined(_WIN32)
    fs::path drive = platform::EnvPath("SystemDrive");
    if (drive.empty()) drive = "C:";
    return fs::path(platform::ToUtf8(drive) + "\\") / "Infinity Library" / std::string(game_id);
#else
    return platform::EnvPath("HOME") / "Games" / "Infinity Library" / std::string(game_id);
#endif
}

} // namespace infinity::core::games
