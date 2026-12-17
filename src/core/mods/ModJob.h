#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/games/InstallInspector.h"
#include "core/mods/ModInstall.h"
#include "core/mods/ModStore.h"
#include "core/system/Download.h"
#include "core/system/Process.h"

namespace infinity::core::mods {

// A file on a mod site: fetched, then checked against its size and MD5 (all GameBanana gives).
struct RemoteArchive {
    std::string url;
    uint64_t size = 0;
    std::string md5; // lower-case hex ("" none)
};

struct ModJobRequest {
    std::string label;                          // what the player sees: the mod's or the file's name
    std::filesystem::path archive;              // the archive, or where the download is kept
    std::optional<RemoteArchive> download;      // fetched into archive first, and deleted once the mod is in
    InstallOptions options;
    std::optional<ModOrigin> origin;            // written into the mod's folder
    std::shared_ptr<IModInstaller> installer;
    std::shared_ptr<IModStore> store;           // the new mod is switched on in it
};

struct ModJobSnapshot {
    enum class Phase { Idle, Downloading, Installing, Done, Failed };
    Phase phase = Phase::Idle;
    double progress = 0;                        // 0..1 of the current phase
    uint64_t received = 0, total = 0;           // Downloading
    std::string label;
    // Failed: also "network", "size", "checksum"; "variants" and "exists" keep the request to try again with
    InstallOutcome outcome;
    bool Busy() const { return phase == Phase::Downloading || phase == Phase::Installing; }
};

// Installs one mod at a time on a thread of its own. Every call returns at once.
class ModJob {
  public:
    explicit ModJob(system::IDownloader &downloader);
    ~ModJob();
    ModJob(const ModJob &) = delete;
    ModJob &operator=(const ModJob &) = delete;

    // false while one runs.
    bool Start(ModJobRequest request);
    ModJobSnapshot Snapshot() const;
    // The last request (to try again: another of the archive's mods, or replacing the one there).
    std::optional<ModJobRequest> Last() const;
    void Cancel();
    // A finished job's result read: Idle again (a download kept for a retry goes).
    void Clear();

  private:
    void Run(ModJobRequest request);
    void Set(ModJobSnapshot::Phase phase, double progress);

    system::IDownloader &downloader_;
    mutable std::mutex mutex_;
    ModJobSnapshot state_;
    std::optional<ModJobRequest> last_;
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

// A game's mods: where they are and how one is installed.
struct GameMods {
    std::shared_ptr<IModStore> store;
    std::shared_ptr<IModInstaller> installer;
    int gamebanana = 0;                          // the game's id there (0: none)
};

// What the Mods page asks of the launcher.
class IModManager {
  public:
    virtual ~IModManager() = default;
    // The game's mods as its folder is now; nullopt for a game whose recomp loads none, or that is not installed.
    virtual std::optional<GameMods> For(const games::InstallFacts &facts) = 0;
    virtual bool Install(ModJobRequest request) = 0;
    virtual ModJobSnapshot Job() const = 0;
    virtual std::optional<ModJobRequest> LastJob() const = 0;
    virtual void Cancel() = 0;
    virtual void Clear() = 0;
    // Where a download of this name is kept until it is installed.
    virtual std::filesystem::path DownloadPath(const std::string &file_name) const = 0;
};

class ModManager final : public IModManager {
  public:
    ModManager(system::IDownloader &downloader, system::IProcessLauncher &processes, std::filesystem::path downloads)
        : processes_(processes), downloads_(std::move(downloads)), job_(downloader) {}

    std::optional<GameMods> For(const games::InstallFacts &facts) override;
    bool Install(ModJobRequest request) override { return job_.Start(std::move(request)); }
    ModJobSnapshot Job() const override { return job_.Snapshot(); }
    std::optional<ModJobRequest> LastJob() const override { return job_.Last(); }
    void Cancel() override { job_.Cancel(); }
    void Clear() override { job_.Clear(); }
    std::filesystem::path DownloadPath(const std::string &file_name) const override;

  private:
    system::IProcessLauncher &processes_;
    std::filesystem::path downloads_;
    ModJob job_;
};

// The store's spec of an installed game whose recomp loads mods (nullopt otherwise).
std::optional<ModStoreSpec> StoreSpecOf(const games::InstallFacts &facts);

} // namespace infinity::core::mods
