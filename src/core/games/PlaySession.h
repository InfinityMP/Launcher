#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/games/GameCommands.h"
#include "core/games/LaunchAdapter.h"
#include "core/games/OtherServersPlay.h"
#include "core/system/Process.h"
#include "core/system/Runner.h"

namespace infinity::core::games {

struct PlaySnapshot {
    enum class Phase { Idle, Preparing, Running, Ended, Failed };
    Phase phase = Phase::Idle;
    std::string game_id;
    int exit_code = 0;
    bool crashed = false;          // an exit the manifest does not call normal
    bool wants_setup = false;      // it ended asking to be set up again (WantsSetup)
    std::string message;           // the manifest's words for the exit code, or why it did not start
    std::string fatal_line;        // the last log line starting with the fatal prefix, when one is found
    std::optional<OfflineStart> offline; // it starts offline, and why: no sign-in, or the service did not answer
    int in_line = -1;              // waiting for a seat on the server: the place in line (0: being seated); -1 not
    uint64_t revision = 0;
};

// Plays one game at a time: what runs before it (Star Fox's shader precompile), then the game, through its runner,
// and how it ended. Every call returns at once.
class PlaySession {
  public:
    explicit PlaySession(system::IProcessLauncher &processes);
    // The recomps' additional setups (launch adapters), when the launcher has them.
    void UseAdapters(const LaunchAdapters &adapters) { adapters_ = &adapters; }
    // What starts a game on a server that is not Infinity's, when its settings have it there.
    void UseOtherServers(OtherServersPlay &servers) { servers_ = &servers; }
    ~PlaySession();
    PlaySession(const PlaySession &) = delete;
    PlaySession &operator=(const PlaySession &) = delete;

    // false when a game is running already.
    bool Play(const InstallFacts &facts, const LaunchContext &context, const system::IRunner *runner, std::string prefix);
    PlaySnapshot Snapshot() const;
    void Stop(); // asks the game to close (its window), as the player would; while waiting for a seat, stops waiting

  private:
    void Run(InstallFacts facts, LaunchContext context, const system::IRunner *runner, std::string prefix);
    void Set(const std::function<void(PlaySnapshot &)> &change);

    // The start a launch adapter gives, when the game has one that applies; nullopt: the manifest's (or it failed: done).
    std::optional<AdapterStart> AdapterStartFor(const InstallFacts &facts, const LaunchContext &context, bool *failed);

    system::IProcessLauncher &processes_;
    const LaunchAdapters *adapters_ = nullptr;
    OtherServersPlay *servers_ = nullptr;
    std::atomic<bool> cancelled_{false};
    mutable std::mutex mutex_;
    PlaySnapshot state_;
    std::shared_ptr<system::IProcess> process_; // the worker's too: it waits for the game after this is gone
    std::shared_ptr<std::atomic<bool>> gone_ = std::make_shared<std::atomic<bool>>(false);
    std::thread worker_;
};

} // namespace infinity::core::games
