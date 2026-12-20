#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/games/GamePacks.h"
#include "core/system/Download.h"

namespace infinity::core::games {

// A newer game library downloaded: the launcher puts it in place when Home is idle (else the next start does).
struct GamePackNews {
    bool ready = false;                // a game of it is new or changed (one coming soon too)
    std::vector<std::string> games;    // the names of those players can add that are new or changed, in its order
    std::vector<std::string> playable; // the ids of those players can add in it and not in this run (out of coming soon, or new)
};

class IGamePackUpdates {
  public:
    virtual ~IGamePackUpdates() = default;
    virtual GamePackNews News() const = 0;
    // The player was told: not again in this run.
    virtual void Told() = 0;
};

// Asks for the published library as the launcher starts, then every hour, on a thread of its own. A newer one is
// downloaded beside the one in use (only the archives whose SHA-256 changed), each game's files read as the launcher
// reads them at a start, and left to be put in place (ChoosePacks); one newer still takes its place. A game for a newer
// launcher, or whose files are broken, stays as this launcher has it; a download that fails leaves everything for the
// next time.
class GamePackUpdater final : public IGamePackUpdates {
  public:
    static constexpr const char *kPublished = "https://github.com/InfinityMP/GameLibrary/releases/latest/download/library.json";

    // in_use: the revision the launcher runs with; offered: the ids of the games players can add in this run.
    GamePackUpdater(system::IDownloader &downloader, std::string url, std::filesystem::path data_dir, int64_t in_use, std::string launcher_version,
                    std::vector<std::string> offered = {});
    ~GamePackUpdater() override;
    GamePackUpdater(const GamePackUpdater &) = delete;
    GamePackUpdater &operator=(const GamePackUpdater &) = delete;

    GamePackNews News() const override;
    void Told() override;
    // One check, now, on this thread (the worker's; tests call it). true: a newer library than the one waiting, if any,
    // waits for the next start.
    bool Check();
    void Start();

  private:
    bool Fetch(const std::string &url, const std::filesystem::path &file, uint64_t size, const std::string &sha256);

    system::IDownloader &downloader_;
    std::string url_;
    std::filesystem::path data_dir_;
    int64_t in_use_;
    int64_t waiting_ = 0; // the revision downloaded for the next start (0: none)
    std::string version_;
    std::vector<std::string> offered_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    GamePackNews news_;
    bool stop_ = false;
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

} // namespace infinity::core::games
