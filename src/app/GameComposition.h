#pragma once

#include <filesystem>
#include <memory>

#include "core/games/GamePacks.h"
#include "core/games/GameService.h"
#include "core/mods/ModJob.h"
#include "core/system/Download.h"
#include "core/system/Process.h"
#include "core/system/Runner.h"

namespace infinity::app {

// The game services as the launcher runs them: the game library's catalog, the player's library, this computer's scan, the
// downloader and the process launcher, and the service the pages (and --setup) use. Built once; owns them all.
class GameComposition {
  public:
    // The data folder is the one main chose (--data-folder, infinity.ini; INFINITY_DATA_DIR for tests and screenshots);
// INFINITY_RECOMPLAUNCHER_DIR points Recomp Launcher's library elsewhere (tests, screenshots): never the player's own.
    // packs: the game library it runs with; it outlives this.
    explicit GameComposition(const core::games::PackSet &packs);
    core::games::IGameService &Games() { return *games_; }
    // The games coming soon: shown on Add a game, never added.
    const core::games::IGameCatalog &ComingSoon() const { return *soon_; }
    // The player's own mods: each game's, and the one install at a time (downloads kept in <data>/downloads/mods).
    core::mods::IModManager &Mods() { return *mods_; }
    void UsePreparation(core::games::IPlayPreparation &preparation) { service_->SetPreparation(&preparation); }
    void UseAdapters(const core::games::LaunchAdapters &adapters) { service_->SetAdapters(adapters); }

  private:
    std::unique_ptr<core::games::IGameCatalog> catalog_, soon_;
    std::unique_ptr<core::games::ILibraryStore> store_;
    std::unique_ptr<core::games::GameLibrary> library_;
    std::unique_ptr<core::system::ISystemProbe> probe_;
    std::unique_ptr<core::system::IDownloader> downloader_;
    std::unique_ptr<core::system::IProcessLauncher> processes_;
    std::unique_ptr<core::mods::IModManager> mods_;
    std::unique_ptr<core::games::IGameService> games_;
    core::games::GameService *service_ = nullptr; // games_, for what only the composition sets
};

// --setup <game>: sets the game up without a window, printing its progress; the process's exit code.
int RunHeadlessSetup(core::games::IGameService &games, const std::string &game_id, const std::filesystem::path &install,
                     const std::filesystem::path &copy, const core::games::InputPaths &inputs, const std::vector<std::string> &accept, bool in_place, bool play_after);

} // namespace infinity::app
