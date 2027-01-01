#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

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
    // packs: the game library it runs with; it outlives this. mods: the online mods each game can be played with.
    explicit GameComposition(const core::games::PackSet &packs, core::games::ModOptions mods = {});
    core::games::IGameService &Games() { return *games_; }
    // The games coming soon: shown on Add a game, never added.
    const core::games::IGameCatalog &ComingSoon() const { return *soon_; }
    const core::games::IGameCatalog &Playable() const { return *catalog_; }
    // The player's own mods: each game's, and the one install at a time (downloads kept in <data>/downloads/mods).
    core::mods::IModManager &Mods() { return *mods_; }
    void UsePreparation(core::games::IPlayPreparation &preparation) { service_->SetPreparation(&preparation); }
    void UseNetwork(std::function<std::map<std::string, std::string>()> network) { service_->SetNetwork(std::move(network)); }
    void UseChoices(std::function<std::map<std::string, std::string>()> choices) { service_->SetChoices(std::move(choices)); }
    void UseAdapters(const core::games::LaunchAdapters &adapters) { service_->SetAdapters(adapters); }
    void UseOtherServers(core::games::OtherServersPlay &servers) { service_->SetOtherServers(servers); }
    // Infinity's list of the apps' versions, asked for at once.
    void UseApproved(core::games::IApprovedMods &approved);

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
// drive: a file drive's address (DriveAddress's; "" none): what the copy and the inputs not given are, first.
// room: the room or server (IsPlace) to start the game straight into, with play_after ("" none).
int RunHeadlessSetup(core::games::IGameService &games, const std::string &game_id, const std::filesystem::path &install,
                     const std::filesystem::path &copy, const core::games::InputPaths &inputs, const std::vector<std::string> &accept, bool accept_community, bool in_place, bool play_after,
                     const std::string &drive = {}, const std::string &room = {});
// --drive-template: a drive.json to fill for every playable game of the catalog.
std::string DriveTemplateFor(const core::games::IGameCatalog &catalog);

} // namespace infinity::app
